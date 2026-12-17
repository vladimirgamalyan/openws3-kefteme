#!/usr/bin/env node
// Tests of the rescue flasher without hardware:  node rescue/tests/test.js
//
//  1. extraction: our parser and WhoopstorMac's original give the same image and settings for whoopstor120.exe; the record
//     matches deneskelenyi's published SHA-256; the app's android/out/firmware.js carries exactly that image and build/fw.bin,
//     the web page's site/firmware.js the same stock image and nothing else (2026-12-17).
//  2. stock path: the reports the page sends (WhoopCore.runFlash 'stock') equal, report by report, what WhoopstorMac's original
//     Programmer.flash sends for the same exe, for three loader versions.
//  3. custom path: the reports equal what tools/isp.py `write build/fw.bin --erase` sends (its own code, run by tests/isp_ref.py
//     through `uv run --script` against a fake loader).
//  4. safety: wrong chip, bad SHA-256, an image past 0xF400, a NAK in the middle, refused setup/prepare/erase, a password, a new
//     loader for the plain path, a low EEPROM area, cancel, no answer: each stops, and nothing is erased or written after it.
//  5. the site: service worker cache list, no external requests, _headers / robots.txt, manifest.
//  6. the Android app: both paths through android/web/android-hid.js and app.js's own transport send the same reports as the
//     direct path; errors, unplugging and a browser without the app bridge.
'use strict';
const fs = require('fs'), path = require('path'), crypto = require('crypto'), { execFileSync } = require('child_process');
const C = require('../site/stc-core.js');
const REF = require('./ref/whoopstormac-core.js');

const RESCUE = path.join(__dirname, '..'), REPO = path.join(RESCUE, '..'), SITE = path.join(RESCUE, 'site');
const EXE = path.join(RESCUE, 'vendor', 'whoopstor120.exe');
const DENES_SHA = 'b833846696b72b77fede4887ad9db5b972ce4f76f09711965ec154b853d0e7b8';
const sha = (b) => crypto.createHash('sha256').update(b).digest('hex');
const hex = (b) => Buffer.from(b).toString('hex');

let passed = 0, failed = 0, skipped = 0;
async function test(name, fn) {
  try { const r = await fn(); if (r === 'skip') { skipped++; console.log('SKIP', name); } else { passed++; console.log('ok  ', name); } }
  catch (e) { failed++; console.log('FAIL', name, '\n     ', e && e.stack ? e.stack.split('\n').slice(0, 3).join('\n      ') : e); }
}
function assert(c, m) { if (!c) throw new Error(m || 'assertion failed'); }
function eq(a, b, m) { if (a !== b) throw new Error((m || 'mismatch') + ': ' + a + ' !== ' + b); }

// ---- the page's embedded images ----
function loadFirmwareJs(file) {
  const sandbox = {};
  new Function('self', fs.readFileSync(file, 'utf8'))(sandbox);
  return sandbox.RESCUE_FW;
}
const FW = loadFirmwareJs(path.join(RESCUE, 'android', 'out', 'firmware.js'));   // the app's: stock and this firmware
const SITE_FW = loadFirmwareJs(path.join(SITE, 'firmware.js'));                  // the web page's: stock only
const clone = (o) => JSON.parse(JSON.stringify(o));
function withCustom(bytes) {                         // a firmware.js whose custom image is `bytes`, with matching size and SHA-256
  const f = clone(FW);
  f.custom.data = Buffer.from(bytes).toString('base64'); f.custom.size = bytes.length; f.custom.sha256 = sha(bytes);
  return f;
}

// ---- mock STC8H USB loader: records every 64-byte report and every decoded frame ----
// opts: ver, minor, eep (EEPROM base byte), chipId, nakAt (block index), setupReply, prepReply, eraseReply, silent,
//       onReply (gets each reply instead of recv)
function mockLoader(opts = {}) {
  const o = Object.assign({ ver: 0x73, minor: 0x0c, eep: 0xf4, chipId: 0xf784 }, opts);
  const mem = new Uint8Array(65536).fill(0xff);
  const reports = [], frames = [];
  let rx = [], pending = [], waiters = [], blockNo = 0, erased = false;
  const reply = (payload) => {
    const n = payload.length, f = new Uint8Array(64);
    f[0] = 0x46; f[1] = 0xb9; f[2] = 0x68; f[3] = 0; f[4] = n + 6;
    f.set(payload, 5);
    let s = 0; for (let i = 2; i < n + 5; i++) s += f[i];
    f[n + 5] = (s >> 8) & 255; f[n + 6] = s & 255; f[n + 7] = 0x16;
    if (o.onReply) { o.onReply(f); return; }
    if (waiters.length) waiters.shift()(f); else pending.push(f);
  };
  const handle = (p) => {
    frames.push(Uint8Array.from(p));
    if (o.silent) return;
    const c = p[0];
    if (c === 0x00) {
      const info = new Uint8Array(40);
      info[16] = o.eep; info[17] = o.ver; info[18] = 0x55; info[20] = o.chipId >> 8; info[21] = o.chipId & 255; info[22] = o.minor;
      reply(info);
    } else if (c === 0x01) reply(o.setupReply || [1]);
    else if (c === 0x05) reply(o.prepReply || [5]);
    else if (c === 0x03) { erased = true; mem.fill(0xff); reply(o.eraseReply || [3, 1, 2, 3, 4, 5, 6, 7]); }
    else if ((c & 0x0f) === 0x02) {
      if (!erased) throw new Error('write before erase');
      const a = o.ver >= 0x75 ? ((p[3] << 24) | (p[4] << 16) | (p[1] << 8) | p[2]) : ((p[1] << 8) | p[2]);
      if (o.ver < 0x75 && (p[3] !== 0x5a || p[4] !== 0xa5)) throw new Error('bad magic');
      if (blockNo++ === o.nakAt) { reply([c & 0x0f, 0x55]); return; }
      mem.set(p.subarray(5), a);
      reply([c & 0x0f, 0x54]);
    } else if (c === 0xff) { /* exit: the unit resets */ }
    else throw new Error('unexpected cmd ' + c);
  };
  return {
    mem, reports, frames, get erased() { return erased; },
    cmds: () => frames.map((f) => f[0]),
    send: async (r) => {
      if (r.length !== 64) throw new Error('report size ' + r.length);
      reports.push(hex(r));
      for (const b of r) rx.push(b);
      while (rx.length >= 5) {
        if (rx[0] !== 0x46 || rx[1] !== 0xb9 || rx[2] !== 0x6a) { rx.shift(); continue; }
        const tot = ((rx[3] << 8) | rx[4]) + 2;
        if (rx.length < tot) break;
        const f = Uint8Array.from(rx.slice(0, tot));
        let s = 0; for (let i = 2; i < tot - 3; i++) s += f[i];
        if (f[tot - 3] !== ((s >> 8) & 255) || f[tot - 2] !== (s & 255) || f[tot - 1] !== 0x16) throw new Error('checksum');
        rx = [];                                       // the rest of the last report is padding
        handle(f.subarray(5, tot - 3));
      }
    },
    recv: (t) => new Promise((res, rej) => {
      if (pending.length) return res(pending.shift());
      waiters.push(res); setTimeout(() => rej(new Error('timeout')), t);
    }),
  };
}

// ---- the Android app's navigator.hid (android/web/android-hid.js) over a fake app bridge ----
function loadShim(bridge) {
  function Navigator() {}
  const win = bridge ? { WS3Usb: bridge } : {};
  new Function('window', 'self', 'Navigator', fs.readFileSync(path.join(RESCUE, 'android', 'web', 'android-hid.js'), 'utf8'))(win, win, Navigator);
  return { win, nav: Object.create(Navigator.prototype) };
}
const APP_DEV = { vendorId: 0x34bf, productId: 0x1001, productName: 'STC USB-ISP', key: '/dev/bus/usb/001/026' };
function appLoader(opts = {}, over = {}) {         // a mock loader behind the bridge: reports cross as base64, replies come back later
  let win;
  const errors = [], calls = [];
  const m = mockLoader(Object.assign({ onReply: (f) => setTimeout(() => win.__ws3.input(Buffer.from(f).toString('base64')), 0) }, opts));
  const bridge = Object.assign({
    request(filters, id) { calls.push('request ' + filters); setTimeout(() => win.__ws3.resolve(id, JSON.stringify({ device: APP_DEV })), 0); },
    open(key) { calls.push('open ' + key); return ''; },
    send(id, b64) { if (id !== 0) return 'report id ' + id; m.send(new Uint8Array(Buffer.from(b64, 'base64'))).catch((e) => errors.push(e)); return ''; },
    close() { calls.push('close'); },
  }, over);
  const s = loadShim(bridge); win = s.win;
  return { m, errors, calls, win, hid: s.nav.hid };
}
// app.js's own makeTransport, cut out of the page's source
const makeTransport = (() => {
  const src = fs.readFileSync(path.join(SITE, 'app.js'), 'utf8');
  const i = src.indexOf('  function makeTransport(dev) {'), j = src.indexOf('\n  }\n', i);
  if (i < 0 || j < 0) throw new Error('makeTransport not found in app.js');
  return new Function(src.slice(i, j + 4) + '\nreturn makeTransport;')();
})();

async function expectThrow(p, re) {
  try { await p; } catch (e) { if (re && !re.test(e.message)) throw new Error('wrong error: ' + e.message); return e; }
  throw new Error('did not throw');
}
function counting() { const c = { n: 0 }; c.fn = async () => { c.n++; return true; }; return c; }

(async () => {
  const haveExe = fs.existsSync(EXE);
  const stockBytes = Buffer.from(FW.stock.data, 'base64'), customBytes = Buffer.from(FW.custom.data, 'base64');

  // ---------------- 1. extraction and embedded images ----------------
  await test('extraction: our parser == WhoopstorMac original, record SHA == deneskelenyi', async () => {
    if (!haveExe) return 'skip';
    const exe = new Uint8Array(fs.readFileSync(EXE));
    const ours = C.loadUpdater(exe), ref = REF.loadUpdater(exe);
    eq(hex(ours.image), hex(ref.image), 'image');
    for (const k of ['title', 'chipName', 'chipId', 'encrypted', 'firmwareLength', 'ispVersion', 'sourceFile']) eq(ours[k], ref[k], k);
    eq(sha(ours.image.subarray(0, ours.firmwareLength)), DENES_SHA, 'record SHA-256');
    eq(ours.title, 'Whoopstor 3 V1.20B-20261207', 'title');
    eq(hex(ours.image), hex(stockBytes), 'android/out/firmware.js stock image');
  });
  await test('extraction: a corrupted record checksum is refused', async () => {
    if (!haveExe) return 'skip';
    const exe = new Uint8Array(fs.readFileSync(EXE));
    const raw = C.findRcdata(exe, 1), off = raw.byteOffset + 4000;
    const bad = exe.slice(); bad[off] ^= 0x01;
    await expectThrow(Promise.resolve().then(() => C.loadUpdater(bad)), /checksum|STC|Corrupted/);
  });
  await test('embedded: firmware.js matches stock/*.json, build/fw.bin and manifest.json', async () => {
    const meta = JSON.parse(fs.readFileSync(path.join(RESCUE, 'stock', 'whoopstor-v120.json'), 'utf8'));
    const man = JSON.parse(fs.readFileSync(path.join(RESCUE, 'manifest.json'), 'utf8'));
    eq(sha(stockBytes), FW.stock.sha256); eq(FW.stock.sha256, meta.sha256); eq(FW.stock.size, 47616); eq(FW.stock.size / 128, 372);
    eq(sha(stockBytes.subarray(0, FW.stock.firmwareLength)), DENES_SHA, 'record');
    eq(man.stock.exe.sha256, meta.exe.sha256); eq(man.stock.transferImage.sha256, FW.stock.sha256);
    const fwbin = fs.readFileSync(path.join(REPO, 'build', 'fw.bin'));
    eq(sha(customBytes), sha(fwbin), 'custom == build/fw.bin (rebuild the site after make)'); eq(FW.custom.sha256, sha(fwbin)); eq(man.custom.sha256, sha(fwbin));
    assert(FW.custom.end <= 0xf400, 'custom end');
  });
  await test('embedded: the web page carries the stock image only, the same as the app', async () => {
    eq(JSON.stringify(Object.keys(SITE_FW).sort()), '["built","stock"]', 'site/firmware.js keys');
    eq(JSON.stringify(SITE_FW.stock), JSON.stringify(FW.stock), 'stock'); eq(SITE_FW.built, FW.built, 'built together');
    const man = JSON.parse(fs.readFileSync(path.join(RESCUE, 'manifest.json'), 'utf8'));
    eq(man.site.carries.join(), 'stock'); eq(man.app.carries.join(), 'stock,custom');
    const html = fs.readFileSync(path.join(SITE, 'index.html'), 'utf8');
    assert(/<button id="bCustom" class="[^"]*\bcustom-only\b/.test(html), 'the custom button is custom-only');
    assert(/class="stock-only" hidden>[^<]*<a href="https:\/\/vladimirgamalyan\.github\.io\/openws3-kefteme\/" rel="noreferrer">/.test(html), 'the GitHub page link');
  });

  // ---------------- 2. stock path == WhoopstorMac ----------------
  for (const [ver, minor, eep] of [[0x73, 0x0c, 0xf4], [0x74, 0x05, 0xf4], [0x75, 0x01, 0xfe]]) {
    await test('stock path == WhoopstorMac Programmer.flash, report by report (loader ' + ver.toString(16) + '/' + minor + ')', async () => {
      if (!haveExe) return 'skip';
      const ref = mockLoader({ ver, minor, eep });
      await new REF.Programmer(ref).flash(REF.loadUpdater(new Uint8Array(fs.readFileSync(EXE))));
      const ours = mockLoader({ ver, minor, eep });
      const ok = await C.runFlash('stock', FW, ours, {});
      assert(ok === true, 'runFlash result');
      eq(ours.reports.length, ref.reports.length, 'report count');
      for (let i = 0; i < ref.reports.length; i++) eq(ours.reports[i], ref.reports[i], 'report ' + i);
      // shape: 00, 01, 05, 03, B2, 92 x 371, FF; the image is in flash
      const cmds = ours.cmds();
      eq(cmds.slice(0, 5).map((c) => c.toString(16)).join(' '), '0 1 5 3 b2');
      eq(cmds.filter((c) => c === 0x92).length, 371); eq(cmds[cmds.length - 1], 0xff); eq(ours.frames[ours.frames.length - 1].length, 1, 'exit has no data');
      eq(hex(ours.mem.subarray(0, stockBytes.length)), hex(stockBytes), 'flash contents');
      assert(!cmds.includes(0x04), 'no option-byte command');
    });
  }
  await test('stock path without the exe: shape and contents (recorded sequence)', async () => {
    const m = mockLoader();
    await C.runFlash('stock', FW, m, {});
    const f = m.frames;
    eq(hex(f[0]), '00'); eq(hex(f[1]), '0100000000000080'); eq(hex(f[2]), '0500005aa5'); eq(hex(f[3]), '0300005aa5');
    eq(f.length, 4 + 372 + 1);
    for (let i = 0; i < 372; i++) {
      const p = f[4 + i], a = i * 128;
      eq(p[0], i ? 0x92 : 0xb2); eq(p[1], a >> 8); eq(p[2], a & 255); eq(p[3], 0x5a); eq(p[4], 0xa5);
      eq(hex(p.subarray(5)), hex(stockBytes.subarray(a, a + 128)));
    }
    eq(hex(f[f.length - 1]), 'ff');
  });

  // ---------------- 3. custom path == tools/isp.py ----------------
  await test('custom path == tools/isp.py write build/fw.bin --erase, report by report', async () => {
    let out;
    try {
      out = execFileSync('uv', ['run', '--script', path.join(__dirname, 'isp_ref.py'), path.join(REPO, 'tools', 'isp.py'), path.join(REPO, 'build', 'fw.bin')],
                         { encoding: 'utf8', maxBuffer: 64 << 20, env: Object.assign({}, process.env, { PYTHONUTF8: '1' }) });
    } catch (e) { throw new Error('uv run failed: ' + e.message); }
    const ref = JSON.parse(out);
    eq(ref.rc, 0, 'isp.py rc');
    const ours = mockLoader();
    const ok = await C.runFlash('custom', FW, ours, {});
    assert(ok === true);
    eq(ours.reports.length, ref.reports.length, 'report count');
    for (let i = 0; i < ref.reports.length; i++) eq(ours.reports[i], ref.reports[i], 'report ' + i);
    const cmds = ours.cmds();
    eq(cmds.slice(0, 5).map((c) => c.toString(16)).join(' '), '0 1 5 3 32');
    eq(cmds.filter((c) => c === 0x12).length, FW.custom.end / 128 - 1); eq(hex(ours.frames[ours.frames.length - 1]), 'ff01');
    eq(hex(ours.mem.subarray(0, customBytes.length)), hex(customBytes), 'flash contents');
    assert(ours.mem.subarray(0xf400).every((b) => b === 0xff), 'nothing at or above 0xF400');
    assert(!cmds.includes(0x04), 'no option-byte command');
  });

  // ---------------- 4. safety ----------------
  for (const kind of ['stock', 'custom']) {
    await test(kind + ': wrong chip ID -> refused after the handshake, nothing erased', async () => {
      const m = mockLoader({ chipId: 0xf785 });
      await expectThrow(C.runFlash(kind, FW, m, {}), /Wrong chip.*Nothing erased/);
      eq(m.cmds().join(','), '0'); assert(!m.erased);
    });
    await test(kind + ': bad SHA-256 -> refused before anything is sent or asked', async () => {
      const f = clone(FW), b = Buffer.from(f[kind].data, 'base64'); b[1000] ^= 0x40; f[kind].data = b.toString('base64');
      const m = mockLoader(), c = counting();
      await expectThrow(C.runFlash(kind, f, m, { confirm: c.fn }), /SHA-256 mismatch/);
      eq(m.reports.length, 0); eq(c.n, 0, 'confirm asked');
    });
    await test(kind + ': wrong size -> refused before anything is sent', async () => {
      const f = clone(FW); f[kind].size += 1;
      const m = mockLoader();
      await expectThrow(C.runFlash(kind, f, m, {}), /size \d+ bytes instead of/);
      eq(m.reports.length, 0);
    });
    await test(kind + ': NAK at block 10 -> stops at once, no further block, no exit', async () => {
      const m = mockLoader({ nakAt: 10 });
      await expectThrow(C.runFlash(kind, FW, m, {}), /did not accept the block at address 0x500/);
      const cmds = m.cmds();
      eq(cmds.length, 4 + 11, 'frames'); assert(cmds[cmds.length - 1] !== 0xff);
    });
    await test(kind + ': setup refused -> nothing erased', async () => {
      const m = mockLoader({ setupReply: [0x80] });
      await expectThrow(C.runFlash(kind, FW, m, {}), /rejected the setup/);
      eq(m.cmds().join(','), '0,1'); assert(!m.erased);
    });
    await test(kind + ': download password asked at prepare -> nothing erased', async () => {
      const m = mockLoader({ prepReply: [0x0f, 0x00] });
      await expectThrow(C.runFlash(kind, FW, m, {}), /password/);
      eq(m.cmds().join(','), '0,1,5'); assert(!m.erased);
    });
    await test(kind + ': erase not confirmed -> no block written', async () => {
      const m = mockLoader({ eraseReply: [0x03] });
      await expectThrow(C.runFlash(kind, FW, m, {}), /did not confirm the erase/);
      eq(m.cmds().join(','), '0,1,5,3');
    });
    await test(kind + ': cancel at the confirmation -> nothing sent', async () => {
      const m = mockLoader();
      eq(await C.runFlash(kind, FW, m, { confirm: async () => false }), false);
      eq(m.reports.length, 0);
    });
    await test(kind + ': checks run before the confirmation, the loader only after it', async () => {
      const m = mockLoader(), seen = [];
      await C.runFlash(kind, FW, m, { confirm: async () => { seen.push(m.reports.length); return true; } });
      eq(seen.join(), '0');
    });
  }
  await test('custom: image past 0xF400 -> refused before anything is sent or asked', async () => {
    const big = new Uint8Array(0xf400 + 1).fill(0x00); big[0] = 0x02;
    const m = mockLoader(), c = counting();
    await expectThrow(C.runFlash('custom', withCustom(big), m, { confirm: c.fn }), /settings area/);
    eq(m.reports.length, 0); eq(c.n, 0);
  });
  await test('custom: image ending exactly at 0xF400 is allowed (488 blocks)', async () => {
    const img = new Uint8Array(0xf400).fill(0x11); img[0] = 0x02;
    const m = mockLoader();
    await C.runFlash('custom', withCustom(img), m, {});
    eq(m.cmds().filter((c) => c === 0x32 || c === 0x12).length, 0xf400 / 128);
  });
  await test('custom: trailing 0xFF padding past 0xF400 does not count (isp.py drops those blocks)', async () => {
    const img = new Uint8Array(0x10000).fill(0xff); img.set(customBytes);
    const m = mockLoader();
    await C.runFlash('custom', withCustom(img), m, {});
    eq(m.cmds().filter((c) => c === 0x32 || c === 0x12).length, FW.custom.end / 128);
  });
  await test('custom: not an OpenWS3 image (first byte not LJMP) -> refused', async () => {
    const img = Uint8Array.from(customBytes); img[0] = 0x00;
    const m = mockLoader();
    await expectThrow(C.runFlash('custom', withCustom(img), m, {}), /LJMP/);
    eq(m.reports.length, 0);
  });
  await test('custom: loader 7.5+ (other address format) -> refused after the handshake', async () => {
    const m = mockLoader({ ver: 0x75, minor: 1 });
    await expectThrow(C.runFlash('custom', FW, m, {}), /different format/);
    eq(m.cmds().join(','), '0');
  });
  await test('custom: settings area reported below the image end -> refused after the handshake', async () => {
    const m = mockLoader({ eep: (FW.custom.end >> 8) - 1 });        // a page below the image's end, whatever its size
    await expectThrow(C.runFlash('custom', FW, m, {}), /settings area/);
    eq(m.cmds().join(','), '0');
  });
  await test('stock: loader that does not answer -> error, nothing but the handshake sent', async () => {
    const m = mockLoader({ silent: true });
    await expectThrow(C.runFlash('stock', FW, m, {}), /timeout/);
    eq(m.cmds().join(','), '0');
  });
  await test('stock: unexpected embedded settings (chip ID) -> refused before anything is sent', async () => {
    const f = clone(FW); f.stock.chipId = 0xf785;
    const m = mockLoader();
    await expectThrow(C.runFlash('stock', f, m, {}), /parameters/);
    eq(m.reports.length, 0);
  });

  // ---------------- 5. the site ----------------
  await test('site: service worker caches every asset, the list is current', async () => {
    const sw = fs.readFileSync(path.join(SITE, 'sw.js'), 'utf8');
    const list = JSON.parse(/const ASSETS = (\[.*?\]);/.exec(sw)[1]);
    const files = fs.readdirSync(SITE).filter((f) => !['sw.js', '_headers', 'robots.txt'].includes(f)).sort();
    eq(JSON.stringify(list), JSON.stringify(['./', ...files]));
    const h = crypto.createHash('sha256'); for (const f of files) h.update(f).update(fs.readFileSync(path.join(SITE, f)));
    eq(/const VERSION = "(\w+)"/.exec(sw)[1], h.digest('hex').slice(0, 16), 'cache version (run tools/build.js after editing the site)');
  });
  await test('site: no external requests (all assets local)', async () => {
    const html = fs.readFileSync(path.join(SITE, 'index.html'), 'utf8');
    assert(!/\ssrc\s*=\s*"(https?:)?\/\//i.test(html) && !/<link[^>]*\shref\s*=\s*"(https?:)?\/\//i.test(html), 'external src/link in index.html');
    for (const [, url] of html.matchAll(/(?:src|href)="([^"]+)"/g)) {
      if (/^https:\/\//.test(url)) continue;         // a plain link the user may follow (the no-referrer policy sends no address)
      assert(fs.existsSync(path.join(SITE, url)), 'missing ' + url);
    }
    assert(/<meta name="referrer" content="no-referrer">/.test(html), 'no-referrer');
    const css = fs.readFileSync(path.join(SITE, 'style.css'), 'utf8');
    assert(!/url\(|@import/.test(css), 'css loads something');
    for (const f of ['app.js', 'stc-core.js', 'firmware.js']) {
      const js = fs.readFileSync(path.join(SITE, f), 'utf8');
      assert(!/\bfetch\(|XMLHttpRequest|WebSocket|EventSource|sendBeacon|import\(/.test(js), f + ' makes requests');
    }
    const man = JSON.parse(fs.readFileSync(path.join(SITE, 'manifest.webmanifest'), 'utf8'));
    for (const i of man.icons) assert(fs.existsSync(path.join(SITE, i.src)), 'icon ' + i.src);
    eq(man.start_url, './');
  });
  await test('site: _headers noindex for all paths, robots.txt disallows all, CSP self only', async () => {
    const h = fs.readFileSync(path.join(SITE, '_headers'), 'utf8');
    assert(/^\/\*\n(  .+\n)*  X-Robots-Tag: noindex, nofollow\n/m.test(h), '_headers');
    assert(/Content-Security-Policy: default-src 'self'/.test(h), 'CSP');
    eq(fs.readFileSync(path.join(SITE, 'robots.txt'), 'utf8'), 'User-agent: *\nDisallow: /\n');
    assert(/<meta name="robots" content="noindex, nofollow">/.test(fs.readFileSync(path.join(SITE, 'index.html'), 'utf8')));
  });

  // ---------------- 6. the Android app ----------------
  await test('android app: stock and custom through android-hid.js and app.js transport == direct path, report by report', async () => {
    for (const kind of ['stock', 'custom']) {
      const direct = mockLoader();
      assert(await C.runFlash(kind, FW, direct, {}) === true);
      const a = appLoader();
      const list = await a.hid.requestDevice({ filters: [{ vendorId: C.VID, productId: C.PID }] });
      eq(list.length, 1); const d = list[0];
      eq(d.productName, 'STC USB-ISP'); eq(d.vendorId, 0x34bf); eq(d.productId, 0x1001); assert(!d.opened);
      await d.open(); assert(d.opened);
      assert(await C.runFlash(kind, FW, makeTransport(d), {}) === true, kind);
      eq(a.errors.length, 0, kind + ' loader errors');
      eq(a.m.reports.length, direct.reports.length, kind + ' report count');
      for (let i = 0; i < direct.reports.length; i++) eq(a.m.reports[i], direct.reports[i], kind + ' report ' + i);
      eq(hex(a.m.mem), hex(direct.mem), kind + ' flash contents');
      await d.close(); assert(!d.opened);
      eq(a.calls.join('|'), 'request [{"vendorId":13503,"productId":4097}]|open /dev/bus/usb/001/026|close');
    }
  });
  await test('android app: bridge errors, unplugging, no bridge in a browser', async () => {
    const r = appLoader({}, { request(f, id) { setTimeout(() => r.win.__ws3.resolve(id, JSON.stringify({ error: 'no permission' })), 0); } });
    await expectThrow(r.hid.requestDevice({ filters: [] }), /no permission/);
    const o = appLoader({}, { open() { return 'Android would not open the device'; } });
    const [od] = await o.hid.requestDevice({ filters: [] });
    await expectThrow(od.open(), /would not open/); assert(!od.opened);
    const s = appLoader({}, { send() { return 'USB write failed'; } });
    const [sd] = await s.hid.requestDevice({ filters: [] }); await sd.open();
    await expectThrow(sd.sendReport(0, new Uint8Array(64)), /USB write failed/);
    const g = appLoader({ silent: true });
    const [gd] = await g.hid.requestDevice({ filters: [] }); await gd.open();
    let gone = null; g.hid.addEventListener('disconnect', (ev) => { gone = ev.device; });
    const t = makeTransport(gd), wait = t.recv(5000);
    g.win.__ws3.gone(); t.fail(new Error('The charger was disconnected from the phone.'));
    await expectThrow(wait, /disconnected/);
    assert(gone === gd && !gd.opened, 'disconnect event');
    const none = loadShim(null);
    assert(!('hid' in none.nav) && !none.win.WS3_APP && !none.win.__ws3, 'no bridge: nothing defined');
  });

  console.log('\n' + passed + ' passed, ' + failed + ' failed' + (skipped ? ', ' + skipped + ' skipped (no rescue/vendor/whoopstor120.exe)' : ''));
  process.exit(failed ? 1 : 0);
})();
