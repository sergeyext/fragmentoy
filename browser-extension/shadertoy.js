// Executed in the page's MAIN world by Firefox; no extension APIs or external
// closures are available here. Save() is a local serializer in the referenced
// third-party adapter, not the site's submit action. Live behavior is unverified.
export async function pageOperation(action, payload) {
    const warn = message => console.warn('[Fragmentoy Bridge]', message);
    if (location.protocol !== 'https:' || !['shadertoy.com', 'www.shadertoy.com'].includes(location.hostname)
        || location.port || !/^\/(new\/?|view\/[A-Za-z0-9]+\/?)$/.test(location.pathname)) return {status: 'waiting'};
    const toy = window.gShaderToy || window.__fragmentoyEditor;
    if (!toy?.mEffect || !toy.mInfo || !toy.mPass?.length || (toy.mState !== undefined && toy.mState !== 1)
        || typeof toy.Save !== 'function') return {status: 'waiting'};
    if (action === 'ready') return {status: 'ready'};
    if (action !== 'export') return {status: 'error', message: 'Unknown page operation'};
    try {
        const project = JSON.parse(JSON.stringify(toy.Save()));
        if (!Array.isArray(project.renderpass)) throw new Error('Invalid editor snapshot');
        // The serialized order corresponds to the editor documents. Prefer those
        // documents to GPU/compiled source so syntax errors and edits survive.
        if (project.renderpass.length === toy.mPass.length) {
            project.renderpass.forEach((pass, i) => {
                const doc = toy.mPass[i]?.mDocs;
                if (typeof doc?.getValue === 'function') pass.code = doc.getValue();
                else warn('Cannot read editor document for ' + pass.name);
            });
        } else warn('Editor pass count differs from snapshot; using serializer sources');
        const supportedPasses = ['image', 'common', 'buffer', 'cubemap', 'volume', 'sound'];
        const supportedInputs = ['texture', 'cubemap', 'volume', 'buffer', 'keyboard'];
        project.renderpass = project.renderpass.filter(pass => {
            if (!supportedPasses.includes(pass.type)) { warn('Skipping unsupported pass: ' + pass.name); return false; }
            pass.inputs = (pass.inputs || []).filter(input => {
                if (supportedInputs.includes(input.ctype ?? input.type)) return true;
                warn('Skipping unsupported input: ' + pass.name + ' / channel ' + input.channel);
                return false;
            });
            return true;
        });
        return {status: 'success', project};
    } catch { return {status: 'error', message: 'Cannot read Shadertoy editor project'}; }
}

export function createPageAdapter(api, bridge) {
    async function execute(tabId, action, payload = null) {
        const [result] = await api.scripting.executeScript({target: {tabId}, world: 'MAIN', func: pageOperation, args: [action, payload]});
        return result?.result || {status: 'waiting'};
    }
    return {
        execute,
        async ready(tabId) {
            try { return (await execute(tabId, 'ready')).status === 'ready'; }
            catch { return false; }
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
