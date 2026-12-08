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
    let complete;
    const c = createController(api, {probe: async () => true}, {ready: async () => true, exportProject: () => new Promise(r => {complete = r;})}, quiet);
    const result = c.run('export');
    assert.equal((await c.status()).canExport, false);
    complete('Exported');
    assert.deepEqual(await result, {message: 'Exported'});
    assert.equal((await c.status()).canExport, true);
});
