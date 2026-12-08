const key = 'fragmentoyPendingImport';
export const newShaderUrl = 'https://www.shadertoy.com/new';

export function createImporter(api, bridge, execute, logger = console, pollMs = 1000) {
    const storage = api.storage.session;
    let timer = null;
    let checking = false;
    let lastMessage = '';
    let report = () => {};
    const getPending = async () => (await storage.get(key))[key];
    function stop() {
        if (timer !== null) clearInterval(timer);
        timer = null;
    }
    function announce(message, warning = false) {
        lastMessage = message;
        report(message);
        logger[warning ? 'warn' : 'info']('[Fragmentoy Bridge]', message);
    }
    async function finish(message, warning = false) {
        await storage.remove(key);
        stop();
        announce(message, warning);
    }
    async function check() {
        if (checking) return;
        checking = true;
        try {
            const pending = await getPending();
            if (!pending) { stop(); return; }
            if (pending.tabId === null) return;
            let tab;
            try { tab = await api.tabs.get(pending.tabId); }
            catch { await finish('Import cancelled: new tab closed'); return; }
            // Wait locally through normal navigation, including login/challenge.
            // Do not reload pages or invoke a challenge-related API.
            if (!['https://www.shadertoy.com/new', 'https://shadertoy.com/new'].some(url => tab.url === url || tab.url === url + '/') || tab.status === 'loading') return;
            let result;
            try { result = await execute(tab.id, 'import', pending); }
            catch { return; } // Navigation may invalidate the execution context.
            if ((await getPending())?.id !== pending.id) return;
            if (result.status === 'waiting') return;
            if (result.status === 'success') await finish('Imported into Shadertoy');
            else await finish(result.message || 'Shadertoy import failed', true);
        } finally { checking = false; }
    }
    function arm() {
        if (timer === null) timer = setInterval(() => {
            check().catch(() => announce('Cannot check pending import', true));
        }, pollMs);
    }
    async function resume() {
        const pending = await getPending();
        if (!pending) return;
        if (pending.tabId === null) { await finish('Import cancelled before tab creation', true); return; }
        announce('Waiting for new Shadertoy editor…');
        arm();
        await check();
    }
    async function start(tab, progress) {
        if (await getPending()) throw new Error('Another import is waiting');
        report = progress;
        const reply = await bridge.exchange('import_project', undefined, () => progress('Waiting for Fragmentoy…'));
        if (reply.status === 'cancelled') return 'Import cancelled';
        if (reply.status !== 'success' || !reply.project) throw new Error(reply.message || 'Fragmentoy export failed');
        // The socket is closed before navigation. Keep the project in extension
        // session storage, independent of the popup and the page's lifetime.
        const pending = {id: crypto.randomUUID(), project: reply.project, tabId: null};
        await storage.set({[key]: pending});
        try {
            const newTab = await api.tabs.create({url: newShaderUrl, active: true});
            pending.tabId = newTab.id;
            await storage.set({[key]: pending});
        } catch {
            await finish('Cannot open new Shadertoy tab', true);
            return lastMessage;
        }
        announce('Waiting for new Shadertoy editor…');
        arm();
        await check();
        return lastMessage;
    }
    async function removed(tabId) {
        if ((await getPending())?.tabId === tabId) await finish('Import cancelled: new tab closed');
    }
    return {start, resume, check, removed, stop, pending: async () => Boolean(await getPending()), status: () => lastMessage};
}
