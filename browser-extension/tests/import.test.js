import test from 'node:test';
import assert from 'node:assert/strict';
import {runInNewContext} from 'node:vm';
import {pageOperation} from '../shadertoy.js';
import {createImporter, newShaderUrl} from '../importer.js';

const project = {ver: '0.1', info: {id: 'published-id', name: 'Imported', username: 'Someone', published: 3}, renderpass: [
    {type: 'image', name: 'Image', code: 'invalid GLSL', inputs: [{ctype: 'texture', channel: 0, src: '/media/a/test.png'}, {ctype: 'texture', channel: 1, src: 'https://external.test/image.png'}], outputs: []}
]};
const quiet = {info() {}, warn() {}};
function setup() {
    const values = {};
    const tabs = new Map([[1, {id: 1, url: 'https://www.shadertoy.com/view/abc123'}]]);
    const storage = {get: async k => ({[k]: structuredClone(values[k])}), set: async obj => Object.assign(values, structuredClone(obj)), remove: async k => {delete values[k];}};
    const api = {storage: {session: storage}, tabs: {
        get: async id => {if (!tabs.has(id)) throw new Error('Closed'); return tabs.get(id);},
        create: async opts => {assert.deepEqual(opts, {url: newShaderUrl, active: true}); const tab = {id: 2, url: newShaderUrl, status: 'loading'}; tabs.set(2, tab); return tab;}
    }};
    let calls = 0;
    const bridge = {exchange: async method => {assert.equal(method, 'import_project'); return {status: 'success', project};}};
    const execute = async (id, action, payload) => {assert.equal(id, 2); assert.equal(action, 'import'); assert.deepEqual(payload.project, project); calls++; return {status: 'success'};};
    return {api, bridge, execute, tabs, values, calls: () => calls};
}
test('pending import uses a new active tab, survives background restart and applies once', async () => {
    const s = setup();
    const first = createImporter(s.api, s.bridge, s.execute, quiet, 100000);
    assert.match(await first.start({id: 1}, () => {}), /Waiting/);
    assert.equal(s.calls(), 0);
    first.stop();
    const next = createImporter(s.api, s.bridge, s.execute, quiet, 100000);
    try {
        s.tabs.get(2).url = 'https://www.shadertoy.com/cdn-cgi/challenge';
        await next.resume();
        assert.equal(s.calls(), 0);
        s.tabs.set(2, {id: 2, url: newShaderUrl, status: 'complete'});
        await next.check(); await next.check();
        assert.equal(s.calls(), 1);
        assert.equal(await next.pending(), false);
        assert.match(next.status(), /Imported/);
        assert.equal(s.tabs.get(1).url, 'https://www.shadertoy.com/view/abc123');
    } finally { next.stop(); }
});
test('closing destination cancels pending import', async () => {
    const s = setup(); const importer = createImporter(s.api, s.bridge, s.execute, quiet, 100000);
    try {
        await importer.start({id: 1}, () => {});
        await importer.removed(1); assert.equal(await importer.pending(), true);
        await importer.removed(2); assert.equal(await importer.pending(), false);
        assert.equal(s.calls(), 0);
    } finally { importer.stop(); }
});
test('waits for editor readiness after the new tab finishes loading', async () => {
    const s = setup(); let attempts = 0;
    const execute = async () => ++attempts === 1 ? {status: 'waiting', reason: 'Editor not ready'} : {status: 'success'};
    const importer = createImporter(s.api, s.bridge, execute, quiet, 100000);
    try {
        await importer.start({id: 1}, () => {});
        s.tabs.set(2, {id: 2, url: newShaderUrl, status: 'complete'});
        await importer.check();
        assert.equal(attempts, 1);
        assert.equal(await importer.pending(), true);
        await importer.check();
        assert.equal(attempts, 2);
        assert.equal(await importer.pending(), false);
        await importer.check();
        assert.equal(attempts, 2);
    } finally { importer.stop(); }
});
test('local editor import retains draft identity and source, warns and never saves or publishes', async () => {
    const warnings = []; let loaded; let loadCalls = 0;
    const toy = {mInfo: {id: '-1', username: 'None', published: 0}, mEffect: {}, mPass: [{}],
        Save() {throw new Error('Must not call serializer on import');},
        async Load(p, flag) {assert.equal(flag, false); loaded = p; loadCalls++;},
        CompileLoaded() {throw new Error('Compile failed');}, SetNeedSave(value) {this.mNeedsSave = value;}};
    const context = {location: new URL(newShaderUrl), URL, window: {gShaderToy: toy}, document: {getElementById: () => null}, console: {warn: (...args) => warnings.push(args.join(' '))}, payload: {id: 'job1', project}, fetch: () => {throw new Error('Unexpected HTTP request');}};
    const run = () => runInNewContext('(' + pageOperation.toString() + ')("import", payload)', context);
    assert.equal((await run()).status, 'success'); assert.equal((await run()).status, 'success');
    assert.equal(loadCalls, 1); assert.equal(loaded.info.id, '-1'); assert.equal(loaded.info.published, 0);
    assert.equal(loaded.info.username, 'None'); assert.equal(loaded.renderpass[0].code, 'invalid GLSL');
    assert.equal(loaded.renderpass[0].inputs.length, 1); assert.equal(toy.mNeedsSave, true);
    assert.match(warnings.join(' '), /channel 1/); assert.match(warnings.join(' '), /compilation/);
});

test('import populates the metadata fields used by the Shadertoy save form', async () => {
    const fields = {sTitle: {value: ''}, sDescription: {value: ''}, sTags: {value: 'draft tag'}};
    const toy = {mInfo: {id: '-1', username: 'Draft'}, mEffect: {}, mPass: [{}],
        Save() {throw new Error('Must not save');}, async Load() {}, SetNeedSave() {}};
    const metadata = {name: 'Имя <shader>', description: 'First line\nSecond line'};
    const context = {location: new URL(newShaderUrl), URL, window: {gShaderToy: toy},
        document: {getElementById: id => fields[id] ?? null}, console: quiet,
        payload: {id: 'metadata', project: {...project, info: metadata}}};
    const reply = await runInNewContext('(' + pageOperation.toString() + ')("import", payload)', context);
    assert.equal(reply.status, 'success');
    assert.equal(fields.sTitle.value, metadata.name);
    assert.equal(fields.sDescription.value, metadata.description);
    assert.equal(fields.sTags.value, 'draft tag');
    assert.equal(toy.mInfo.name, metadata.name);
    assert.equal(toy.mInfo.description, metadata.description);
});

test('import preserves video media paths and rejects nonlocal video filepaths', async () => {
    let loaded;
    const warnings = [];
    const toy = {mInfo: {}, mEffect: {}, mPass: [{}], Save() {}, async Load(p) {loaded = p;}};
    const videoProject = {...project, renderpass: [{...project.renderpass[0], inputs: [
        {channel: 0, type: 'video', filepath: '/media/a/abc.webm'},
        {channel: 1, type: 'video', filepath: 'https://shadertoy.com/media/a/def.ogv'},
        {channel: 2, type: 'video', filepath: 'https://external.test/abc.webm'}
    ]}]};
    const context = {location: new URL(newShaderUrl), URL, window: {gShaderToy: toy},
        document: {getElementById: () => null}, console: {warn: (...args) => warnings.push(args.join(' '))},
        payload: {id: 'video', project: videoProject}};
    const result = await runInNewContext('(' + pageOperation.toString() + ')("import", payload)', context);
    assert.equal(result.status, 'success');
    assert.deepEqual(Array.from(loaded.renderpass[0].inputs, input => input.channel), [0, 1]);
    assert.equal(loaded.renderpass[0].inputs[1].filepath, '/media/a/def.ogv');
    assert.match(warnings.join(' '), /channel 2/);
});
