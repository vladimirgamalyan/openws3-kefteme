#!/usr/bin/env node
// Takes the stock firmware out of VIFLY's Windows updater (whoopstor120.exe) without running it.
//
//   node rescue/tools/extract.js --download      fetch the updater into rescue/vendor/ (a folder of its own), then extract
//   node rescue/tools/extract.js [EXE]           extract from EXE (default rescue/vendor/whoopstor120.exe)
//
// The updater is STC's generic "release project" program: an RCDATA resource encrypted with a byte-table stream cipher holds
// the download settings and the firmware, which is itself encrypted with a key only the chip knows and is sent as it is.
// The parsing is WhoopstorMac's (site/stc-core.js): every record's checksum is verified, and an updater whose settings it does
// not reproduce exactly (hardware options, serial numbers, passwords, another chip, ...) is refused.
//
// Writes rescue/stock/whoopstor-v120.bin (the transfer image, as WhoopstorMac builds it: the firmware record padded with 0xFF
// to a 512-byte boundary) and rescue/stock/whoopstor-v120.json (download settings and provenance).
'use strict';
const fs = require('fs'), path = require('path'), crypto = require('crypto');
const C = require('../site/stc-core.js');

const RESCUE = path.join(__dirname, '..');
const URL_EXE = 'https://cdn.shopify.com/s/files/1/0690/1035/8568/files/whoopstor120.exe?v=1796629089';   // from https://viflydrone.com/pages/download-center
const PAGE = 'https://viflydrone.com/pages/download-center';
// What this build was made from (2026-12-13).  The firmware record matches the image deneskelenyi/WhoopStor-3-Flasher publishes
// (firmware/whoopstor3-v1.20b-encrypted.bin, v1.20B-20261207, 47508 bytes).
const KNOWN = {
  exeSize: 360448, exeSha256: 'ccb0d615f229554240b8066a38bfbe5cd169b0a166b9411eec5e839af164c564',
  recordSize: 47508, recordSha256: 'b833846696b72b77fede4887ad9db5b972ce4f76f09711965ec154b853d0e7b8',
};
const sha = (b) => crypto.createHash('sha256').update(b).digest('hex');

async function main() {
  const args = process.argv.slice(2);
  const any = args.includes('--any');                // accept an updater other than the known one (its checks still apply)
  let exePath = args.find((a) => !a.startsWith('--')) || path.join(RESCUE, 'vendor', 'whoopstor120.exe');
  if (args.includes('--download')) {
    const dir = path.join(RESCUE, 'vendor');
    fs.mkdirSync(dir, { recursive: true });
    exePath = path.join(dir, 'whoopstor120.exe');
    const r = await fetch(URL_EXE);
    if (!r.ok) throw new Error('download failed: HTTP ' + r.status);
    fs.writeFileSync(exePath, Buffer.from(await r.arrayBuffer()));
    console.log('downloaded', URL_EXE, '->', exePath);
  }
  if (!fs.existsSync(exePath)) throw new Error(exePath + ' not found: run with --download, or download ' + URL_EXE + ' into rescue/vendor/');
  const exe = new Uint8Array(fs.readFileSync(exePath));
  const exeSha = sha(exe);
  console.log('updater', exePath, exe.length, 'bytes, SHA-256', exeSha);
  if (!any && (exe.length !== KNOWN.exeSize || exeSha !== KNOWN.exeSha256))
    throw new Error('this is not the whoopstor120.exe this build was checked against (' + KNOWN.exeSha256 + '); rerun with --any to accept it');

  const img = C.loadUpdater(exe);                    // throws on a bad checksum or an unsupported setting
  const record = img.image.subarray(0, img.firmwareLength);
  const recSha = sha(record), imgSha = sha(img.image);
  console.log('title', JSON.stringify(img.title), '| chip', img.chipName, '0x' + img.chipId.toString(16), '| encrypted', img.encrypted,
              '| ISP', img.ispVersion, '|', img.sourceFile);
  console.log('firmware record', img.firmwareLength, 'bytes, SHA-256', recSha);
  console.log('transfer image ', img.image.length, 'bytes, SHA-256', imgSha, '(' + img.image.length / 128 + ' blocks of 128)');
  if (!any && (img.firmwareLength !== KNOWN.recordSize || recSha !== KNOWN.recordSha256))
    throw new Error('the firmware record differs from the known V1.20B image ' + KNOWN.recordSha256);
  if (img.chipId !== C.CHIP_ID || !img.encrypted) throw new Error('unexpected download settings');
  const m = /V(\d+\.\d+\w*)-(\d{8})/.exec(img.title);

  const out = path.join(RESCUE, 'stock');
  fs.mkdirSync(out, { recursive: true });
  fs.writeFileSync(path.join(out, 'whoopstor-v120.bin'), img.image);
  const meta = {
    title: img.title, version: m ? m[1] : img.title, date: m ? m[2] : '', chipName: img.chipName, chipId: img.chipId,
    encrypted: img.encrypted, ispVersion: img.ispVersion, sourceFile: img.sourceFile,
    firmwareLength: img.firmwareLength, recordSha256: recSha, size: img.image.length, sha256: imgSha,
    exe: { name: path.basename(exePath), url: URL_EXE, page: PAGE, size: exe.length, sha256: exeSha },
    reference: { deneskelenyi: { size: KNOWN.recordSize, sha256: KNOWN.recordSha256, match: recSha === KNOWN.recordSha256 } },
  };
  fs.writeFileSync(path.join(out, 'whoopstor-v120.json'), JSON.stringify(meta, null, 2) + '\n');
  console.log('wrote', path.join(out, 'whoopstor-v120.bin'), 'and whoopstor-v120.json');
}
main().catch((e) => { console.error('error:', e.message); process.exit(1); });
