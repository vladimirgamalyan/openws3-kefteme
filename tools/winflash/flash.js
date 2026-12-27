#!/usr/bin/env node
// WhoopStor V3 with this firmware: telemetry, flashing and the watchdog test from a command line, through node-hid
// (Windows, also macOS and Linux).  The loader sequence is Programmer.flashPlain of rescue/site/stc-core.js, the code the
// rescue page and its Android app run (rescue/tests).  It writes only a plain OpenWS3 image, never sends the option bytes
// (loader command 0x04) and has no path for the manufacturer's firmware.
//
//   node flash.js status                  the running firmware's telemetry (nothing is sent)
//   node flash.js info                    loader handshake only (the unit must already be in its loader)
//   node flash.js flash FILE [--stop]     check FILE (an OpenWS3 image ending below 0xF400), restart the unit into its loader,
//                                         write FILE, wait for the firmware; it refuses while the unit charges unless --stop
//                                         (send STOP first) is given, and in developer mode
//   node flash.js wdt-test                one watchdog test (USB.md command 12): STOP, developer mode, the test, then the
//                                         telemetry after the restart; three in a row lock the unit out (README.md)
'use strict';
const fs = require('fs');
const path = require('path');
const crypto = require('crypto');
const HID = require('node-hid');
const core = require(path.join(__dirname, '..', '..', 'rescue', 'site', 'stc-core.js'));

const VID = 0x34bf, FW_PID = 0x1004;                // the firmware; the chip's loader has the same vendor id and another product id
const CMD = { STOP: 1, ISP: 6, DEV_ENTER: 7, WDT_TEST: 12 };
const SCR_DEV = 14;
const sleep = ms => new Promise(r => setTimeout(r, ms));

const find = match => HID.devices().find(d => d.vendorId === VID && match(d.productId));
const isFw = p => p === FW_PID, isLoader = p => p !== FW_PID;
async function waitFor(match, ms) {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(250)) { const d = find(match); if (d) return d; }
  return null;
}
const open = d => HID.HIDAsync.open(d.path);
async function send64(dev, bytes) {                 // report id 0, then 64 bytes
  const b = new Array(65).fill(0);
  bytes.forEach((x, i) => { b[i + 1] = x; });
  await dev.write(b);
}

// telemetry pages 1 and 2 (USB.md); the newest of each within ms, since the reports queue up while nobody reads
async function telemetry(dev, ms) {
  const st = {};
  for (const end = Date.now() + ms; Date.now() < end;) {
    const r = await dev.read(300);
    if (!r || r.length < 64 || r[0] !== 0x57 || r[1] !== 0x33 || !r[2] || r[2] !== r[63]) continue;
    const u16 = i => (r[i] << 8) | r[i + 1];
    if (r[3] === 1) st.p1 = { run: r[8] & 1, volt: (r[8] >> 1) & 3, lockout: (r[8] >> 4) & 1, wdtReset: r[8] >> 7, stop: r[11],
                              alarm: r[12] & 15, screen: r[12] >> 4, cmdSeq: r[16], cmdRes: r[17], phase: r[25],
                              state: Array.from(r.subarray(18, 24)), v: [0, 1, 2, 3, 4, 5].map(k => u16(38 + 2 * k)) };
    else if (r[3] === 2) st.p2 = { build: (u16(57) * 65536 + u16(59)) >>> 0, dirty: r[61], wdtCount: r[62] };
  }
  return st;
}
const buildStr = p2 => p2 ? p2.build.toString(16).toUpperCase().padStart(8, '0') + (p2.dirty ? ' (uncommitted sources)' : '') : '?';
function show(st) {
  const p = st.p1;
  if (!p) return console.log('no telemetry');
  console.log('build ' + buildStr(st.p2) + ' | charging ' + p.run + ' | screen ' + p.screen + ' | stop ' + p.stop + ' | alarm ' + p.alarm +
              ' | watchdog reset ' + p.wdtReset + ', count ' + (st.p2 ? st.p2.wdtCount : '?') + ', lockout ' + p.lockout);
  console.log('port states ' + p.state.join(' ') + ' | mV ' + p.v.map(x => Math.round(x * 1.0986)).join(' '));
}

function transport(dev) {
  return {
    send: r => send64(dev, r),
    recv: async t => { const b = await dev.read(t); if (!b) throw new Error('no answer'); return new Uint8Array(b); },
  };
}
const log = m => console.log('  ' + m);

async function status() {
  const d = find(isFw);
  if (!d) {
    const l = find(isLoader);
    console.log(l ? 'The unit is in its loader (product id ' + l.productId.toString(16) + ').' : 'No unit found.');
    return l ? 0 : 1;
  }
  const dev = await open(d);
  try { const st = await telemetry(dev, 1500); show(st); return st.p1 ? 0 : 1; } finally { await dev.close(); }
}

async function info() {
  const d = find(isLoader);
  if (!d) { console.log('No loader found: hold the LEFT button while plugging in USB-C, or let `flash` restart the unit.'); return 1; }
  const dev = await open(d);
  try {
    const r = await new core.Programmer(transport(dev), log).xfer(Uint8Array.of(0x00), 2000);
    console.log('chip ' + JSON.stringify(core.chipInfo(r)));
    return 0;
  } finally { await dev.close(); }
}

async function stopIfCharging(dev, st, allow) {     // returns the telemetry once the unit is not charging, or null
  if (!st.p1.run) return st;
  if (!allow) { console.log('The unit is charging: refusing (pass --stop to stop it first).'); return null; }
  console.log('stopping the charge');
  await send64(dev, [CMD.STOP, 0, 0]);
  for (const t = Date.now() + 5000; Date.now() < t;) { st = await telemetry(dev, 800); if (st.p1 && !st.p1.run) return st; }
  console.log('The unit did not stop.');
  return null;
}

async function flash(file, allowStop) {
  const bytes = new Uint8Array(fs.readFileSync(file));
  const end = core.checkCustomImage(bytes);         // an OpenWS3 image (LJMP first) that ends below the settings at 0xF400
  console.log('image ' + file + ': ' + bytes.length + ' B, ends 0x' + end.toString(16) + ', SHA-256 ' +
              crypto.createHash('sha256').update(bytes).digest('hex').slice(0, 16));
  let ld = find(isLoader);
  if (!ld) {
    const d = find(isFw);
    if (!d) { console.log('No unit found.'); return 1; }
    const dev = await open(d);
    try {
      let st = await telemetry(dev, 1500);
      if (!st.p1) { console.log('No telemetry: not restarting the unit.'); return 1; }
      console.log('running build ' + buildStr(st.p2));
      if (st.p1.screen === SCR_DEV) { console.log('Developer mode: leave it first.'); return 1; }
      if (!(st = await stopIfCharging(dev, st, allowStop))) return 1;
      console.log('restarting the unit into its loader');
      await send64(dev, [CMD.ISP, 0, 0]).catch(() => {});
    } finally { await dev.close().catch(() => {}); }
    if (!(ld = await waitFor(isLoader, 8000))) { console.log('The loader did not show up.'); return 1; }
  }
  await sleep(300);
  const dev = await open(ld);
  try {
    let last = -1;
    await new core.Programmer(transport(dev), log).flashPlain(bytes, (f, label, i, n) => {
      const step = Math.floor(f * 4);
      if (step !== last) { last = step; log(label + ' ' + i + '/' + n); }
    });
  } finally { await dev.close().catch(() => {}); }
  const d = await waitFor(isFw, 10000);
  if (!d) { console.log('Written, but the firmware did not show up within 10 s.'); return 1; }
  await sleep(500);
  const fw = await open(d);
  try { const st = await telemetry(fw, 1500); console.log('done: running build ' + buildStr(st.p2)); } finally { await fw.close(); }
  return 0;
}

async function wdtTest() {
  let d = find(isFw);
  if (!d) { console.log('No unit found.'); return 1; }
  const dev = await open(d);
  try {
    let st = await telemetry(dev, 1500);
    if (!st.p1) { console.log('No telemetry.'); return 1; }
    if (st.p1.lockout) { console.log('The unit is locked out already: unplug the power to restart it.'); return 1; }
    if (!(st = await stopIfCharging(dev, st, true))) return 1;
    if (st.p1.screen !== SCR_DEV) {
      await send64(dev, [CMD.DEV_ENTER, 1 + Math.floor(Math.random() * 255), 0x5d]);
      for (const t = Date.now() + 3000; Date.now() < t;) { st = await telemetry(dev, 600); if (st.p1 && st.p1.screen === SCR_DEV) break; }
      if (!st.p1 || st.p1.screen !== SCR_DEV) { console.log('The unit did not enter developer mode.'); return 1; }
    }
    console.log('watchdog test sent: the unit should restart in about 2.5 s');
    await send64(dev, [CMD.WDT_TEST, 0x57, 0, 0x44, 0x54]);            // the key 'W' 'D' 'T' in bytes 1, 3, 4
  } finally { await dev.close().catch(() => {}); }
  const t0 = Date.now();
  while (find(isFw) && Date.now() - t0 < 6000) await sleep(100);
  if (find(isFw)) { console.log('The unit did not restart within 6 s: the watchdog did not fire.'); return 1; }
  if (!(d = await waitFor(isFw, 15000))) { console.log('The unit did not come back within 15 s (still in its loader?).'); return 1; }
  console.log('restarted, back on USB after ' + ((Date.now() - t0) / 1000).toFixed(1) + ' s');
  await sleep(500);
  const fw = await open(d);
  try { show(await telemetry(fw, 1500)); } finally { await fw.close(); }
  return 0;
}

(async () => {
  const [cmd, file] = process.argv.slice(2);
  let rc;
  if (cmd === 'status') rc = await status();
  else if (cmd === 'info') rc = await info();
  else if (cmd === 'flash' && file && file !== '--stop') rc = await flash(file, process.argv.includes('--stop'));
  else if (cmd === 'wdt-test') rc = await wdtTest();
  else { console.log('usage: node flash.js status | info | flash FILE [--stop] | wdt-test'); rc = 2; }
  process.exit(rc);
})().catch(e => { console.error('error: ' + e.message); process.exit(1); });
