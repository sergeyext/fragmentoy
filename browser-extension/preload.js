// The local controller capture is adapted from Shadertoy-Chrome-Plugin's
// shadertoy-preload.js (MIT; see LICENSE-Shadertoy-Plugin.txt). It does not
// intercept network traffic. December 2026 moved the controller into a closure.
(() => {
    if (!/^\/(new\/?|view\/[A-Za-z0-9]+\/?)$/.test(location.pathname)) return;
    if (window.__fragmentoyCaptureInstalled) return;
    window.__fragmentoyCaptureInstalled = true;
    let original = window.initWatchCapture;
    function capture(ctor) {
        for (const name of ['Load', 'startRendering', 'initCaptureUI']) {
            const method = ctor?.prototype?.[name];
            if (typeof method !== 'function' || method.__fragmentoyWrapped) continue;
            const wrapped = function (...args) {
                window.__fragmentoyEditor = this;
                return Reflect.apply(method, this, args);
            };
            wrapped.__fragmentoyWrapped = true;
            ctor.prototype[name] = wrapped;
        }
    }
    function init(...args) {
        const result = typeof original === 'function' ? Reflect.apply(original, this, args) : undefined;
        capture(args[0]);
        return result;
    }
    try {
        Object.defineProperty(window, 'initWatchCapture', {
            configurable: true,
            enumerable: true,
            get: () => init,
            set: fn => { if (fn !== init) original = fn; }
        });
    } catch { console.warn('[Fragmentoy Bridge] Cannot capture Shadertoy editor bootstrap'); }
})();
