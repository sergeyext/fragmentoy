// Executed in the page's MAIN world by Firefox; no extension APIs or external
// closures are available here. Save() is a local serializer in the referenced
// third-party adapter, not the site's submit action. Live behavior is unverified.
export async function pageOperation(action, payload) {
    const warn = message => console.warn('[Fragmentoy Bridge]', message);
    if (location.protocol !== 'https:' || !['shadertoy.com', 'www.shadertoy.com'].includes(location.hostname)
        || location.port || !/^\/(new\/?|view\/[A-Za-z0-9]+\/?)$/.test(location.pathname)) return {status: 'waiting'};
    const toy = window.gShaderToy || window.__fragmentoyEditor;
    if (!toy) return {status: 'waiting', reason: 'Shadertoy controller not found'};
    if (!toy.mEffect || !toy.mInfo || !toy.mPass?.length || (toy.mState !== undefined && toy.mState !== 1))
        return {status: 'waiting', reason: 'Shadertoy editor not initialized'};
    if (typeof toy.Save !== 'function') return {status: 'waiting', reason: 'Shadertoy serializer hook not found'};
    if (action === 'ready') return {status: 'ready'};
    if (!['export', 'import'].includes(action)) return {status: 'error', message: 'Unknown page operation'};
    try {
        const importing = action === 'import';
        if (importing && (!/^\/new\/?$/.test(location.pathname) || typeof toy.Load !== 'function'))
            return {status: 'waiting', reason: 'Shadertoy load hook not ready'};
        if (importing && window.__fragmentoyAppliedImport === payload.id) return {status: 'success'};
        const project = JSON.parse(JSON.stringify(importing ? payload.project : toy.Save()));
        if (!Array.isArray(project.renderpass)) throw new Error('Invalid editor snapshot');
        if (!importing && project.info?.date == null && toy.mInfo.date != null) {
            project.info = {...project.info, date: toy.mInfo.date};
        }
        if (!importing && project.info?.date == null) {
            // The editor serializer can omit metadata that is shown on the shader page.
            const match = document.body?.innerText.match(/^Created by\s+[^\n]+?\s+in\s+(\d{4}-\d{2}-\d{2})\b/m);
            if (match) {
                const timestamp = Date.parse(match[1] + 'T00:00:00Z');
                if (Number.isFinite(timestamp) && new Date(timestamp).toISOString().slice(0, 10) === match[1])
                    project.info = {...project.info, date: String(timestamp / 1000)};
            }
        }
        // The serialized order corresponds to the editor documents. Prefer those
        // documents to GPU/compiled source so syntax errors and edits survive.
        if (!importing && project.renderpass.length === toy.mPass.length) {
            project.renderpass.forEach((pass, i) => {
                const doc = toy.mPass[i]?.mDocs;
                if (typeof doc?.getValue === 'function') pass.code = doc.getValue();
                else warn('Cannot read editor document for ' + pass.name);
            });
        } else if (!importing) warn('Editor pass count differs from snapshot; using serializer sources');
        const supportedPasses = ['image', 'common', 'buffer', 'cubemap', 'volume', 'sound'];
        const supportedInputs = ['texture', 'cubemap', 'volume', 'buffer', 'keyboard', 'video'];
        project.renderpass = project.renderpass.filter(pass => {
            if (!supportedPasses.includes(pass.type)) { warn('Skipping unsupported pass: ' + pass.name); return false; }
            pass.inputs = (pass.inputs || []).filter(input => {
                if (supportedInputs.includes(input.ctype ?? input.type)) {
                    const type = input.ctype ?? input.type;
                    const mediaPath = input.filepath ?? input.src;
                    if (type === 'video') {
                        let media;
                        try { media = new URL(mediaPath, location.origin); } catch { /* Invalid URL. */ }
                        if (!media || !['https://shadertoy.com', 'https://www.shadertoy.com'].includes(media.origin) ||
                            media.search || media.hash ||
                            !/^\/media\/a\/[A-Za-z0-9]+\.(webm|ogv|mp4)$/.test(media.pathname)) {
                            warn('Skipping unsupported input: ' + pass.name + ' / channel ' + input.channel);
                            return false;
                        }
                        if (input.filepath != null) input.filepath = media.pathname;
                        if (input.src != null) input.src = media.pathname;
                    }
                    if (!importing || !input.src || ['https://shadertoy.com', 'https://www.shadertoy.com'].includes(new URL(input.src, location.origin).origin)) return true;
                }
                warn('Skipping unsupported input: ' + pass.name + ' / channel ' + input.channel);
                return false;
            });
            return true;
        });
        if (!importing) return {status: 'success', project};

        // Load only into the fresh /new draft. Load/CompileLoaded are local
        // editor hooks observed in the upstream adapter; live compatibility
        // and the handling of compile errors must be checked in Firefox.
        const info = {...toy.mInfo};
        for (const key of ['name', 'description', 'tags']) {
            if (project.info?.[key] !== undefined) info[key] = project.info[key];
        }
        project.info = {...info, id: '-1', published: 0};
        await toy.Load(project, false);
        if (toy.mInfo) Object.assign(toy.mInfo, project.info);
        // Shadertoy's save form reads these fields directly; mInfo alone does not update them.
        for (const [id, value] of [['sTitle', info.name], ['sDescription', info.description], ['sTags', info.tags?.join(', ')]]) {
            const el = document.getElementById(id);
            if (!el || typeof value !== 'string') continue;
            if ('value' in el) el.value = value;
            else el.textContent = value;
        }
        if (typeof toy.CompileLoaded === 'function') {
            try { await toy.CompileLoaded(); }
            catch { warn('Imported source may contain compilation errors'); }
        }
        if (typeof toy.SetNeedSave === 'function') toy.SetNeedSave(true);
        else toy.mNeedsSave = true;
        window.__fragmentoyAppliedImport = payload.id;
        return {status: 'success'};
    } catch { return {status: 'error', message: action === 'import' ? 'Cannot load Shadertoy editor project' : 'Cannot read Shadertoy editor project'}; }
}

export function createPageAdapter(api, bridge) {
    async function execute(tabId, action, payload = null) {
        const [result] = await api.scripting.executeScript({target: {tabId}, world: 'MAIN', func: pageOperation, args: [action, payload]});
        if (result?.error) throw new Error('Shadertoy script execution failed');
        return result?.result || {status: 'waiting'};
    }
    return {
        execute,
        async ready(tabId) {
            try {
                const result = await execute(tabId, 'ready');
                if (result.reason) console.info('[Fragmentoy Bridge]', result.reason);
                return result.status === 'ready';
            } catch { return false; }
        },
        async exportProject(tab, progress) {
            const snapshot = await execute(tab.id, 'export');
            if (snapshot.status !== 'success') throw new Error(snapshot.message || 'Shadertoy editor not ready; reload the shader tab if necessary.');
            const reply = await bridge.exchange('export_project', snapshot.project, status => progress(status === 'awaiting_user' ? 'Waiting for Fragmentoy save dialog…' : 'Fragmentoy is importing…'));
            if (reply.status === 'error') throw new Error(reply.message || 'Fragmentoy import failed');
            return reply.status === 'cancelled' ? 'Export cancelled' : 'Exported to Fragmentoy';
        }
    };
}
