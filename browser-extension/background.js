import {createBridge} from './bridge.js';
import {createController} from './controller.js';
import {createPageAdapter} from './shadertoy.js';
import {createImporter} from './importer.js';

// Firefox's persistent background page owns the request even if the popup closes
// while Fragmentoy is waiting for the user to dismiss a save dialog.
const bridge = createBridge();
const adapter = createPageAdapter(browser, bridge);
const importer = createImporter(browser, bridge, adapter.execute);
const controller = createController(browser, bridge, {...adapter, importProject: importer.start, pending: importer.pending, importStatus: importer.status});
browser.tabs.onRemoved.addListener(tabId => importer.removed(tabId).catch(() => console.warn('[Fragmentoy Bridge] Cannot cancel pending import')));
importer.resume().catch(() => console.warn('[Fragmentoy Bridge] Cannot resume pending import'));
browser.runtime.onMessage.addListener((request, sender) => {
    if (sender.url !== browser.runtime.getURL('popup.html')) return undefined;
    if (request.action === 'status') return controller.status();
    if (['export', 'import'].includes(request.action)) return controller.run(request.action);
    return undefined;
});
