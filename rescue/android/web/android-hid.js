// navigator.hid for the WS3 Rescue Android app: the page keeps its WebHID code, and these calls go to the app's USB code
// (MainActivity.Bridge, exposed as window.WS3Usb). Loaded before stc-core.js and app.js; does nothing in a browser.
'use strict';
(function () {
  const B = window.WS3Usb;
  if (!B) return;
  self.WS3_APP = true;

  const b64e = (u) => { let s = ''; for (let i = 0; i < u.length; i++) s += String.fromCharCode(u[i]); return btoa(s); };
  const b64d = (s) => { const b = atob(s), u = new Uint8Array(b.length); for (let i = 0; i < b.length; i++) u[i] = b.charCodeAt(i); return u; };
  const listeners = {};
  const pending = new Map();
  let seq = 0, current = null;

  class AppHidDevice {
    constructor(info) {
      this.vendorId = info.vendorId; this.productId = info.productId; this.productName = info.productName || '';
      this.collections = []; this.opened = false; this._key = info.key; this._input = [];
    }
    addEventListener(type, fn) { if (type === 'inputreport') this._input.push(fn); }
    removeEventListener(type, fn) { if (type === 'inputreport') this._input = this._input.filter((f) => f !== fn); }
    async open() { const e = B.open(this._key); if (e) throw new Error(e); this.opened = true; }
    async close() { if (current === this) B.close(); this.opened = false; }
    async sendReport(reportId, data) {
      const u = data instanceof Uint8Array ? data : ArrayBuffer.isView(data) ? new Uint8Array(data.buffer, data.byteOffset, data.byteLength) : new Uint8Array(data);
      const e = B.send(reportId, b64e(u));
      if (e) throw new Error(e);
    }
  }

  // called by the app (WebView.evaluateJavascript)
  self.__ws3 = {
    resolve(id, json) {
      const p = pending.get(id); if (!p) return;
      pending.delete(id);
      const r = JSON.parse(json);
      if (r.error) { p.rej(new Error(r.error)); return; }
      current = new AppHidDevice(r.device);
      p.res([current]);
    },
    input(b64) {
      const d = current; if (!d || !d.opened) return;
      const u = b64d(b64), ev = { device: d, reportId: 0, data: new DataView(u.buffer) };
      for (const f of d._input) f(ev);
    },
    gone() {
      const d = current; if (!d) return;
      d.opened = false; current = null;
      for (const f of listeners.disconnect || []) f({ device: d });
    },
  };

  const hid = {
    requestDevice(opts) {
      return new Promise((res, rej) => { const id = ++seq; pending.set(id, { res, rej }); B.request(JSON.stringify((opts && opts.filters) || []), id); });
    },
    async getDevices() { return current ? [current] : []; },
    addEventListener(type, fn) { (listeners[type] = listeners[type] || []).push(fn); },
    removeEventListener(type, fn) { listeners[type] = (listeners[type] || []).filter((f) => f !== fn); },
  };
  Object.defineProperty(Navigator.prototype, 'hid', { configurable: true, get: () => hid });
})();
