import test from 'node:test';
import assert from 'node:assert/strict';
import {createBridge, endpoint} from '../bridge.js';
import {createController, isShadertoy} from '../controller.js';

class Socket extends EventTarget {
    static requests = [];
    constructor(url) {
        super(); assert.equal(url, endpoint);
        queueMicrotask(() => this.dispatchEvent(new Event('open')));
    }
    send(text) {
        const r = JSON.parse(text); Socket.requests.push(r);
        for (const status of ['awaiting_user', 'success']) {
            this.dispatchEvent(new MessageEvent('message', {data: JSON.stringify({version: 1, id: r.id, status})}));
        }
    }
    close() {}
}
const quiet = {info() {}, warn() {}};
test('loopback request, progress, final reply and availability', async () => {
    const bridge = createBridge(Socket);
    assert.equal(await bridge.probe(), true);
    const progress = [];
    const project = {renderpass: []};
    assert.equal((await bridge.exchange('export_project', project, s => progress.push(s))).status, 'success');
    assert.deepEqual(progress, ['awaiting_user']);
    assert.deepEqual(Socket.requests[0], {version: 1, id: '1', method: 'export_project', project});
});
test('domain boundary and unavailable bridge', async () => {
    assert.equal(isShadertoy('https://www.shadertoy.com/new'), true);
    for (const u of ['http://shadertoy.com/new', 'https://shadertoy.com.evil.test/', 'https://other.test/']) assert.equal(isShadertoy(u), false);
    const api = {tabs: {query: async () => [{id: 4, url: 'https://www.shadertoy.com/new'}]}};
    const c = createController(api, {probe: async () => false}, {}, quiet);
    assert.deepEqual(await c.status(), {canExport: false, canImport: false, message: 'Fragmentoy unavailable'});
});
test('background operation does not depend on popup lifetime', async () => {
    const api = {tabs: {query: async () => [{id: 4, url: 'https://www.shadertoy.com/new'}]}};
    const started = Promise.withResolvers();
    const complete = Promise.withResolvers();
    const c = createController(api, {probe: async () => true}, {ready: async () => true, exportProject: () => {started.resolve(); return complete.promise;}}, quiet);
    const result = c.run('export');
    await started.promise;
    assert.equal((await c.status()).canExport, false);
    complete.resolve('Exported');
    assert.deepEqual(await result, {message: 'Exported'});
    assert.equal((await c.status()).canExport, true);
});
test('import is available on any tab, including tabs without URL permission', async () => {
    for (const tab of [{id: 4, url: 'https://example.com/'}, {id: 4}, null]) {
        let imported = 0;
        const api = {tabs: {query: async () => tab ? [tab] : []}};
        const adapter = {
            ready: async () => {assert.fail('Must not inspect non-Shadertoy tabs');},
            exportProject: async () => {assert.fail('Must not export non-Shadertoy tabs');},
            importProject: async source => {assert.equal(source, null); imported++; return 'Imported';}
        };
        const c = createController(api, {probe: async () => true}, adapter, quiet);
        assert.deepEqual(await c.status(), {canExport: false, canImport: true, message: 'Fragmentoy connected'});
        assert.deepEqual(await c.run('export'), {message: 'Open Shadertoy first.'});
        assert.deepEqual(await c.run('import'), {message: 'Imported'});
        assert.equal(imported, 1);
        const unavailable = createController(api, {probe: async () => false}, adapter, quiet);
        assert.deepEqual(await unavailable.status(), {canExport: false, canImport: false, message: 'Fragmentoy unavailable'});
    }
});
