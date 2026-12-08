import {createBridge} from './bridge.js';
import {createController} from './controller.js';
import {createPageAdapter} from './shadertoy.js';

// Firefox's persistent background page owns the request even if the popup closes
// while Fragmentoy is waiting for the user to dismiss a save dialog.
const bridge = createBridge();
const controller = createController(browser, bridge, createPageAdapter(browser, bridge));
browser.runtime.onMessage.addListener((request, sender) => {
    if (sender.url !== browser.runtime.getURL('popup.html')) return undefined;
    if (request.action === 'status') return controller.status();
    if (['export', 'import'].includes(request.action)) return controller.run(request.action);
    return undefined;
});
