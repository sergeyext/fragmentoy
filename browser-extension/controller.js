export function isShadertoy(url) {
    try {
        const u = new URL(url);
        return u.protocol === 'https:' && ['shadertoy.com', 'www.shadertoy.com'].includes(u.hostname) && !u.port;
    } catch { return false; }
}

export function createController(api, bridge, adapter, logger = console) {
    let busy = false;
    let message = '';
    async function activeTab() {
        const [tab] = await api.tabs.query({active: true, currentWindow: true});
        return tab && isShadertoy(tab.url) ? tab : null;
    }
    async function status() {
        const tab = await activeTab();
        if (!tab) return {canExport: false, canImport: false, message: 'Open Shadertoy first.'};
        if (busy || (adapter.pending && await adapter.pending())) return {canExport: false, canImport: false, message: message || adapter.importStatus?.() || 'Waiting for Shadertoy editor…'};
        if (!await bridge.probe()) return {canExport: false, canImport: false, message: 'Fragmentoy unavailable'};
        const ready = adapter.exportProject && await adapter.ready(tab.id);
        return {canExport: Boolean(ready), canImport: Boolean(adapter.importProject), message: message || adapter.importStatus?.() || 'Fragmentoy connected'};
    }
    async function run(action) {
        if (busy || (adapter.pending && await adapter.pending())) return {message: 'Another operation is running'};
        busy = true;
        message = 'Transferring project…';
        logger.info('[Fragmentoy Bridge]', action, 'started');
        try {
            const tab = await activeTab();
            if (!tab) throw new Error('Open Shadertoy first.');
            const operation = action === 'export' ? adapter.exportProject : adapter.importProject;
            if (!operation) throw new Error('Operation not implemented');
            message = await operation(tab, progress => { message = progress; });
            logger.info('[Fragmentoy Bridge]', action, message);
        } catch (error) {
            message = error.message || 'Transfer failed';
            logger.warn('[Fragmentoy Bridge]', action, message);
        } finally { busy = false; }
        return {message};
    }
    return {status, run};
}
