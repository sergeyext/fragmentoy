import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {runInNewContext} from 'node:vm';
import {pageOperation, createPageAdapter} from '../shadertoy.js';

const fixture = {ver: '0.1', info: {name: 'Example'}, renderpass: [
    {type: 'buffer', name: 'Buffer A', code: 'compiled A', outputs: [{id: 1, channel: 0}], inputs: []},
    {type: 'image', name: 'Image', code: 'compiled Image', inputs: [{channel: 0, ctype: 'buffer', id: 1}, {channel: 1, ctype: 'webcam'}], outputs: []}
]};
function mockPage() {
    const warnings = [];
    const toy = {mInfo: {}, mEffect: {}, mPass: ['unsaved A', 'invalid GLSL'].map(code => ({mDocs: {getValue: () => code}})), Save: () => fixture};
    const context = {location: new URL('https://www.shadertoy.com/view/abc123'), URL, window: {gShaderToy: toy}, document: {body: {innerText: ''}}, console: {warn: (...args) => warnings.push(args.join(' '))}, fetch: () => {throw new Error('Unexpected network request');}};
    const execute = (action, payload) => runInNewContext('(' + pageOperation.toString() + ')(action, payload)', {...context, action, payload});
    return {context, toy, execute, warnings};
}
test('export uses current documents, preserves supported inputs and warns for omissions', async () => {
    const {execute, warnings} = mockPage();
    const reply = JSON.parse(JSON.stringify(await execute('export')));
    assert.equal(reply.status, 'success');
    assert.deepEqual(reply.project.renderpass.map(p => p.code), ['unsaved A', 'invalid GLSL']);
    assert.deepEqual(reply.project.renderpass[1].inputs, [{channel: 0, ctype: 'buffer', id: 1}]);
    assert.equal(fixture.renderpass[1].inputs.length, 2);
    assert.match(warnings[0], /Image.*channel 1/);
});
test('export includes the editor creation date when the serializer omits it', async () => {
    const {toy, execute} = mockPage();
    toy.mInfo.date = '1709164800';
    const reply = await execute('export');
    assert.equal(reply.project.info.date, '1709164800');
    assert.equal(fixture.info.date, undefined);
});
test('export retains the serializer date when it is present', async () => {
    const {toy, execute} = mockPage();
    toy.mInfo.date = '1709164800';
    toy.Save = () => ({...fixture, info: {date: '1709251200'}});
    const reply = await execute('export');
    assert.equal(reply.project.info.date, '1709251200');
});
test('export reads the creation date shown on the shader page', async () => {
    const {context, execute} = mockPage();
    context.document.body.innerText = 'hash voronoi grid\nCreated by yufengjie in 2026-12-08 (CC-BY-NC-SA-4.0)\nViews: 91';
    const reply = await execute('export');
    assert.equal(reply.project.info.date, '1796688000');
});
test('editor capture preserves bootstrap and method behavior', async () => {
    const ctx = {location: new URL('https://www.shadertoy.com/new'), window: {}, console};
    runInNewContext(readFileSync(new URL('../preload.js', import.meta.url), 'utf8'), ctx);
    let bootstrapCalls = 0;
    ctx.window.initWatchCapture = () => {bootstrapCalls++; return 42;};
    class Toy { Load(arg) { return arg + 1; } }
    assert.equal(ctx.window.initWatchCapture(Toy), 42);
    const toy = new Toy();
    assert.equal(toy.Load(6), 7);
    assert.equal(ctx.window.__fragmentoyEditor, toy);
    assert.equal(bootstrapCalls, 1);
});
test('export adapter uses MAIN world and returns cancellation without mutating tab', async () => {
    const calls = [];
    const api = {scripting: {executeScript: async options => {calls.push(options); return [{result: {status: 'success', project: fixture}}];}}};
    const bridge = {exchange: async (method, project) => {assert.equal(method, 'export_project'); assert.equal(project, fixture); return {status: 'cancelled'};}};
    const adapter = createPageAdapter(api, bridge);
    assert.equal(await adapter.exportProject({id: 7}, () => {}), 'Export cancelled');
    assert.equal(calls[0].world, 'MAIN');
    assert.equal(calls[0].target.tabId, 7);
});

test('export preserves video inputs with local media paths and rejects unsupported sources', async () => {
    const {toy, execute, warnings} = mockPage();
    toy.Save = () => ({...fixture, renderpass: [fixture.renderpass[0], {...fixture.renderpass[1], inputs: [
        {channel: 0, ctype: 'video', src: '/media/a/abc.webm'},
        {channel: 1, type: 'video', filepath: 'https://shadertoy.com/media/a/def.ogv'},
        {channel: 2, ctype: 'video', src: 'https://elsewhere.test/abc.webm'}
    ]}]});
    const result = JSON.parse(JSON.stringify(await execute('export')));
    assert.equal(result.status, 'success');
    assert.deepEqual(result.project.renderpass[1].inputs.map(input => input.channel), [0, 1]);
    assert.equal(result.project.renderpass[1].inputs[1].filepath, '/media/a/def.ogv');
    assert.match(warnings.join(' '), /Image.*channel 2/);
});

test('export keeps Shadertoy MP4 video paths', async () => {
    const {toy, execute} = mockPage();
    toy.Save = () => ({...fixture, renderpass: [fixture.renderpass[0], {...fixture.renderpass[1], inputs: [
        {channel: 0, type: 'video', filepath: '/media/a/3405e48f.mp4'},
        {channel: 3, type: 'video', filepath: '/media/a/c3a071ec.mp4'}
    ]}]});
    const result = JSON.parse(JSON.stringify(await execute('export')));
    assert.deepEqual(result.project.renderpass[1].inputs.map(input => input.channel), [0, 3]);
});
