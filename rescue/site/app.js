// WhoopStor V3 rescue flasher: the page.  The flashing itself is WhoopCore.runFlash (stc-core.js); this file is the UI around it.
'use strict';
(function () {
  const C = self.WhoopCore, FW = self.RESCUE_FW;
  const hasCustom = !!FW.custom;        // the Android app carries this firmware too; the web page only the stock one (tools/build.js)
  const $ = (id) => document.getElementById(id);
  const blocksWord = (n) => n + (n === 1 ? ' block' : ' blocks');
  const dot = (m) => /[.!?…]$/.test(m) ? m : m + '.';
  let device = null, transport = null, busy = false, wake = null;

  // ---- log ----
  function log(m) {
    const t = new Date().toLocaleTimeString('en-GB', { hour12: false });
    $('log').textContent += '[' + t + '] ' + m + '\n';
  }

  // ---- what the page carries ----
  const fmtDate = (iso) => new Date(iso).toLocaleString('en-GB', { year: 'numeric', month: '2-digit', day: '2-digit', hour: '2-digit', minute: '2-digit' });
  function about() {
    const rows = [
      ['Page build', fmtDate(FW.built)],
      ['Stock', FW.stock.name + ', ' + FW.stock.size + ' bytes (' + blocksWord(FW.stock.size / 128) + '), SHA-256 ' + FW.stock.sha256],
      ['', 'firmware record in the VIFLY updater: ' + FW.stock.firmwareLength + ' bytes, SHA-256 ' + FW.stock.recordSha256],
    ];
    if (hasCustom) rows.push(['This firmware', FW.custom.name + ', built ' + fmtDate(FW.custom.built) + ', ' + FW.custom.size + ' bytes (up to 0x' + FW.custom.end.toString(16).toUpperCase() + '), SHA-256 ' + FW.custom.sha256]);
    const dl = $('about');
    for (const [k, v] of rows) {
      const dt = document.createElement('dt'), dd = document.createElement('dd');
      dt.textContent = k; dd.textContent = v; dl.append(dt, dd);
    }
    $('stockInfo').textContent = FW.stock.name + ' · SHA-256 ' + FW.stock.sha256.slice(0, 12) + '…';
    if (hasCustom) $('customInfo').textContent = FW.custom.name + ' · SHA-256 ' + FW.custom.sha256.slice(0, 12) + '…';
    for (const el of document.querySelectorAll('.custom-only')) el.hidden = !hasCustom;
    for (const el of document.querySelectorAll('.stock-only')) el.hidden = hasCustom;
  }

  // ---- can this browser flash at all ----
  // Decided by the features themselves: a secure page and WebHID (navigator.hid). The browser's name and the Android and Chrome
  // versions only explain why not and what to do; they never turn away a browser that has the features.
  const secure = window.isSecureContext, hasHid = 'hid' in navigator;
  const REQ = 'Chrome on Android has USB access (WebHID) only from Android 17 and Chrome 158 on.';
  const OTHER = 'This phone can flash with the WS3 Rescue app for Android (works from Android 8 on), or flash the charger from a computer in Chrome or Edge.';
  function browserOf(ua) {
    const m = (re) => { const r = re.exec(ua); return r ? r[1] : null; };
    let v;
    if (/; wv\)/.test(ua) || /Telegram|FBA[NV]|Instagram|Line\//.test(ua)) return { name: 'an app\'s built-in browser', inApp: true };
    if ((v = m(/SamsungBrowser\/(\d+)/))) return { name: 'Samsung Internet ' + v };
    if ((v = m(/MiuiBrowser\/(\d+)/))) return { name: 'Mi Browser ' + v };
    if ((v = m(/YaBrowser\/(\d+)/))) return { name: 'Yandex Browser ' + v };
    if ((v = m(/(?:OPR|OPX)\/(\d+)/))) return { name: 'Opera ' + v };
    if ((v = m(/Edg(?:A|iOS)?\/(\d+)/))) return { name: 'Edge ' + v };
    if ((v = m(/(?:Firefox|FxiOS)\/(\d+)/))) return { name: 'Firefox ' + v, never: true };
    if ((v = m(/CriOS\/(\d+)/))) return { name: 'Chrome ' + v };
    if ((v = m(/Chrome\/(\d+)/))) return { name: 'Chrome ' + v, chrome: +v };
    if (/Safari\//.test(ua)) return { name: 'Safari', never: true };
    return { name: 'This browser' };
  }
  function explain(androidMajor) {
    const ua = navigator.userAgent, b = browserOf(ua);
    const ios = /iPhone|iPad|iPod/.test(ua) || (/Macintosh/.test(ua) && navigator.maxTouchPoints > 1);
    const android = /Android/.test(ua);
    let title = 'Flashing is not possible here', why;
    if (!secure) {
      why = 'The page is not open at a secure address (https:// is required). Browsers give USB access to secure pages only. Open it at an address that starts with https://.';
    } else if (ios) {
      title = 'iPhone and iPad cannot flash';
      why = 'Browsers on iPhone and iPad give pages no access to USB devices (WebHID). You need an Android phone or a computer with Chrome or Edge.';
    } else if (b.inApp) {
      title = 'Open the page in Chrome';
      why = 'The page is open in another app\'s built-in browser (Telegram, for example), which has no USB access. Open it in Chrome: menu ⋮ → “Open in browser” or “Open in Chrome”.' + (android ? ' ' + REQ + ' ' + OTHER : '');
    } else if (android) {
      title = 'The page cannot flash from this phone';
      const old = androidMajor && androidMajor < 17;
      let fix = '';
      if (!b.chrome) fix = 'Open the page in Chrome.';
      else if (b.chrome < 158) fix = old ? '' : 'Update Chrome.';
      else if (old) fix = 'Chrome here is recent enough, but Android 17 or newer is needed.';
      why = b.name + ' on Android' + (androidMajor ? ' ' + androidMajor : '') + ': no WebHID, that is, no access for the page to USB devices. ' + REQ + ' ' + (fix ? fix + ' ' : '') + OTHER;
    } else if (b.never) {
      why = b.name + ' does not support WebHID, that is, access for the page to USB devices. Open the page in Chrome, Edge or Opera.';
    } else {
      why = b.name + ': WebHID, that is, access for the page to USB devices, is missing or turned off here. Update the browser or open the page in Chrome or Edge.';
    }
    $('nohidTitle').textContent = title;
    $('nohidWhy').textContent = why;
  }
  function support() {
    if (self.WS3_APP) $('connectHint').textContent = 'Tap “Connect” and allow the app to access the charger (STC USB-ISP).';
    if (secure && hasHid) return true;
    explain(0);
    $('nohid').hidden = false;
    document.body.classList.add('nohid');
    log('No WebHID: secure=' + secure + ', hid=' + hasHid + ', ' + navigator.userAgent);
    // Chrome's user agent says "Android 10; K" on every phone: the real version comes from the client hints
    const ud = navigator.userAgentData, ua = /Android (\d+)/.exec(navigator.userAgent);
    if (ud && ud.getHighEntropyValues && ud.platform === 'Android') {
      ud.getHighEntropyValues(['platformVersion', 'model']).then((h) => {
        log('Device: ' + (h.model || '?') + ', Android ' + (h.platformVersion || '?'));
        const major = parseInt(h.platformVersion, 10);
        if (major) explain(major);
      }).catch(() => { /* the generic text stays */ });
    } else if (ua && ua[1] !== '10') {
      explain(+ua[1]);
    }
    return false;
  }

  // ---- offline ----
  function offline() {
    const el = $('offline');
    if (self.WS3_APP) { el.textContent = 'Android app: works offline'; el.classList.add('ok'); return; }
    if (!('serviceWorker' in navigator) || !secure) { el.textContent = 'The page will not open offline (no service worker).'; return; }
    navigator.serviceWorker.register('sw.js').then(() => navigator.serviceWorker.ready).then((reg) => {
      el.textContent = 'Saved: works offline'; el.classList.add('ok');
      if (reg.active) reg.active.postMessage('version');
    }).catch((e) => { el.textContent = 'Could not save the page for offline use: ' + e.message; });
    navigator.serviceWorker.addEventListener('message', (e) => { if (e.data && e.data.version) log('Offline cache ' + e.data.cache); });
    const hadController = !!navigator.serviceWorker.controller;   // a new version took over (not the first install)
    navigator.serviceWorker.addEventListener('controllerchange', () => {
      if (!hadController) return;
      el.textContent = 'A new version of the page has loaded: reopen it when you are not flashing'; el.classList.add('ok');
      log('New version of the page installed.');
    });
  }

  // ---- USB: WhoopstorMac's transport (page_tail.html) + the reply queue is emptied before each send, and a lost device fails the wait ----
  function makeTransport(dev) {
    const queue = [], waiters = [];
    let size = 64;
    for (const c of dev.collections) for (const r of c.outputReports || []) {
      let bits = 0; for (const it of r.items) bits += it.reportSize * it.reportCount;
      if (bits) size = bits / 8;
    }
    dev.addEventListener('inputreport', (ev) => {
      const d = new Uint8Array(ev.data.buffer, ev.data.byteOffset, ev.data.byteLength).slice();
      if (waiters.length) waiters.shift().res(d); else queue.push(d);
    });
    return {
      async send(r) { queue.length = 0; const out = new Uint8Array(size); out.set(r.subarray(0, size)); await dev.sendReport(0, out); },
      recv(ms) {
        if (queue.length) return Promise.resolve(queue.shift());
        return new Promise((res, rej) => {
          const w = { res: (d) => { clearTimeout(t); res(d); }, rej: (e) => { clearTimeout(t); rej(e); } };
          const t = setTimeout(() => { const i = waiters.indexOf(w); if (i >= 0) waiters.splice(i, 1); rej(new Error('the bootloader did not answer within ' + ms / 1000 + ' s')); }, ms);
          waiters.push(w);
        });
      },
      fail(e) { while (waiters.length) waiters.shift().rej(e); },
    };
  }

  function setStatus(text, cls) { const s = $('devStatus'); s.textContent = text; s.className = 'status' + (cls ? ' ' + cls : ''); }
  function sync() {
    const can = secure && hasHid;
    $('bConnect').disabled = busy || !can;
    $('bStock').disabled = $('bCustom').disabled = busy || !can || !device;
  }
  async function closeDevice() {
    const d = device; device = null; transport = null;
    if (d) try { await d.close(); } catch (e) { /* already gone */ }
  }

  async function connect() {
    if (busy) return;
    try {
      const list = await navigator.hid.requestDevice({ filters: [{ vendorId: C.VID, productId: C.PID }] });
      if (!list.length) { setStatus('Nothing selected. Tap “Connect” again and choose STC USB Writer.', 'bad'); return; }
      await closeDevice();
      const d = list[0];
      if (!d.opened) await d.open();
      device = d; transport = makeTransport(d);
      setStatus('Connected: ' + (d.productName || 'STC USB Writer'), 'ok');
      log('Opened ' + (d.productName || '?') + ' ' + d.vendorId.toString(16) + ':' + d.productId.toString(16) + '. No commands sent yet.');
      $('result').hidden = true;
    } catch (e) {
      setStatus('Could not open the device: ' + e.message + '. Unplug the cable, hold the left button, plug the cable back in and tap “Connect”.', 'bad');
      log('Connection error: ' + e.message);
    } finally { sync(); }
  }

  // ---- confirmation ----
  function ask(title, text) {
    return new Promise((resolve) => {
      const dlg = $('dlg');
      $('dlgTitle').textContent = title; $('dlgText').textContent = text;
      const done = (v) => { $('dlgYes').onclick = $('dlgNo').onclick = null; dlg.onclose = null; if (dlg.open) dlg.close(); resolve(v); };
      $('dlgYes').onclick = () => done(true);
      $('dlgNo').onclick = () => done(false);
      dlg.onclose = () => done(false);                // the back gesture / Esc
      dlg.showModal();
    });
  }

  function result(ok, title, text, steps) {
    const r = $('result');
    r.hidden = false; r.className = 'card ' + (ok ? 'ok' : 'bad');
    $('resTitle').textContent = title; $('resText').textContent = text;
    const ol = $('resSteps'); ol.textContent = '';
    for (const s of steps || []) { const li = document.createElement('li'); li.textContent = s; ol.append(li); }
    r.scrollIntoView({ behavior: 'smooth', block: 'start' });
  }

  const RETRY = ['Unplug the cable from the charger.', 'Hold the LEFT button and, without letting go, plug the cable back in.', 'Tap “Connect”, choose STC USB Writer and try again.'];

  async function flash(kind) {
    if (busy || !device) return;
    const e = kind === 'stock' ? FW.stock : FW.custom;
    const blocks = kind === 'stock' ? e.size / 128 : e.end / 128;
    busy = true; sync();
    $('result').hidden = true;
    $('work').hidden = false; $('warn').hidden = true;
    $('workTitle').textContent = kind === 'stock' ? 'Stock VIFLY V1.20' : 'This firmware';
    $('prog').value = 0; $('progText').textContent = 'Checking the image…';
    let sent = false, erased = false;
    log('--- ' + e.name);
    try {
      const done = await C.runFlash(kind, FW, transport, {
        log,
        confirm: async () => {
          const yes = await ask(kind === 'stock' ? 'Restore stock VIFLY V1.20?' : 'Install this firmware?',
            'The charger\'s firmware will be erased and replaced with ' + e.name + '. That is ' + blocksWord(blocks) + ', about 20 seconds. ' +
            'Do not unplug the cable until “Done” appears. If something goes wrong, the charger can be flashed again: the bootloader cannot be erased.');
          if (yes) {
            sent = true;
            $('warn').hidden = false; $('progText').textContent = 'Identifying the chip…';
            try { if ('wakeLock' in navigator) wake = await navigator.wakeLock.request('screen'); } catch (x) { /* not critical */ }
          }
          return yes;
        },
        info: (ci) => log('Bootloader: chip 0x' + ci.id.toString(16).toUpperCase() + ', version ' + ci.loader + ', settings area from 0x' + ci.eepromBase.toString(16).toUpperCase()),
        progress: (p, label, i, n) => {
          if (label === C.L('pErase')) { erased = true; $('progText').textContent = 'Erasing…'; return; }
          $('prog').value = p;
          $('progText').textContent = label === C.L('pDone') ? 'Done' : 'Writing: block ' + i + ' of ' + n;
        },
      });
      if (!done) {
        log('Cancelled, nothing was sent to the charger.');
        $('work').hidden = true;
        return;
      }
      $('warn').hidden = true;
      await closeDevice();
      setStatus('Firmware written. Unplug the cable.', 'ok');
      result(true, 'Done: ' + (kind === 'stock' ? 'stock VIFLY V1.20 written' : 'this firmware written'),
        'The bootloader accepted every block.',
        ['Unplug the cable from the phone.', 'Power the charger as usual, from its own power supply, without holding any button.',
          kind === 'stock' ? 'The boot screen should show version V1.20.' : 'The screen header should show 4.35 V and a current of 0.3–0.6 A.',
          'Only then insert the batteries.']);
    } catch (err) {
      $('warn').hidden = true; $('work').hidden = true;
      log('ERROR: ' + err.message);
      if (!sent) {
        result(false, 'Flashing not started', dot(err.message),
          ['Nothing was sent to the charger; its firmware is untouched.', 'Open the page while online and reload it (pull down), then try again.']);
      } else {
        await closeDevice();
        setStatus('Disconnected. Reconnect while holding the left button.', 'bad');
        if (!erased) {
          result(false, 'Stopped, nothing erased', dot(err.message) + ' The firmware on the charger is untouched.',
            /\bchip\b/.test(err.message) ? ['Check that the device connected really is a WhoopStor V3 charger.', ...RETRY] : RETRY);
        } else {
          result(false, 'Flashing interrupted', dot(err.message) + ' The charger\'s firmware is erased or only partly written: the charger will not start until it is flashed again. ' +
            'This can be fixed: the bootloader lives in the chip\'s ROM and cannot be erased.', [...RETRY, 'You can install either of the two firmwares.']);
        }
      }
    } finally {
      if (wake) { try { await wake.release(); } catch (x) { /* ignore */ } wake = null; }
      busy = false; sync();
    }
  }

  // ---- wiring ----
  about();
  offline();
  const ok = support();
  if (ok) {
    navigator.hid.addEventListener('disconnect', (ev) => {
      if (ev.device !== device) return;
      if (transport) transport.fail(new Error('The charger was disconnected from the phone.'));
      device = null; transport = null;
      if (!busy) setStatus('Not connected', '');
      log('USB: the device was disconnected.');
      sync();
    });
  }
  $('bConnect').onclick = connect;
  $('bStock').onclick = () => flash('stock');
  $('bCustom').onclick = () => { if (hasCustom) flash('custom'); };
  window.addEventListener('beforeunload', (e) => { if (busy) { e.preventDefault(); e.returnValue = ''; } });
  sync();
})();
