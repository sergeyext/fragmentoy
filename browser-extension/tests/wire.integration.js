import test from 'node:test';
import assert from 'node:assert/strict';
import {spawn} from 'node:child_process';
import {once} from 'node:events';
import {fileURLToPath} from 'node:url';
import {createBridge} from '../bridge.js';

test('real loopback WebSocket transfers original Shadertoy JSON both ways', {timeout: 10000}, async t => {
    const server = spawn(process.env.PYTHON || 'python3', [fileURLToPath(new URL('./mock_server.py', import.meta.url))], {stdio: ['ignore', 'pipe', 'pipe']});
    const exited = once(server, 'exit');
    t.after(async () => {server.kill(); await exited;});
    await new Promise((resolve, reject) => {
        let output = '';
        server.stdout.on('data', chunk => {output += chunk; if (output.includes('READY ')) resolve();});
        server.stderr.on('data', chunk => {output += chunk;});
        server.once('error', reject);
        server.once('exit', code => reject(new Error('Mock server exited: ' + code + '\n' + output)));
    });
    const bridge = createBridge();
    assert.equal(await bridge.probe(), true);
    const initial = await bridge.exchange('import_project');
    assert.equal(initial.status, 'success');
    assert.equal(initial.project.renderpass[0].name, 'Image');
    const project = {...initial.project, info: {...initial.project.info, name: 'Round trip'}};
    project.renderpass[0].code = '// unsaved source\ninvalid GLSL';
    assert.equal((await bridge.exchange('export_project', project)).status, 'success');
    assert.deepEqual((await bridge.exchange('import_project')).project, project);
});
