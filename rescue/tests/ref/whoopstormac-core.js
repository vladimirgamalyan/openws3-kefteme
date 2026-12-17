// Reference copy, unchanged below this header: WhoopstorMac src/core.js at commit fdc33d6e834ae06de498c7e8339cb2b7e708fa64
// (https://github.com/TomElpunkt/WhoopstorMac), MIT License, Copyright (c) 2026 TomElpunkt; full notice in rescue/LICENSE-WhoopstorMac.
// The tests run it against the mock loader to get the byte stream the stock path must reproduce.
// WhoopStor updater core: reads STC "release project" .exe files and talks to the
// STC8H USB-HID bootloader. Shared by the browser page and the Node test harness.
(function (root) {
  'use strict';

  // Byte table of the STC template's resource cipher (from the updater, VA 0x430044).

  // ---- Messages (de / en) ----
  const MSG = {
    de: {
      noMz: 'Keine Windows-EXE (MZ fehlt).', noPe: 'Keine gültige PE-Datei.', rva: 'RVA außerhalb der Sektionen',
      noRc: 'Kein RCDATA-Bereich in der EXE.', noRcId: 'RCDATA #{0} nicht gefunden.',
      noStc: 'Unbekanntes Format: entschlüsselte Daten beginnen nicht mit "STC".',
      badRec: 'Defekter Datensatz bei {0}', badSum: 'Prüfsumme falsch bei Datensatz 0x{0}', missRec: 'Datensatz 0x{0} fehlt.',
      pChip: 'Chip-ID 0x{0} (erwartet STC8H8K64U, 0xF784)', pOpt: 'Updater schreibt Hardware-Optionen',
      pTrim: 'Updater speichert Taktwerte im Programmbereich', pSer: 'Updater schreibt Seriennummern/IDs',
      pUser: 'Updater schreibt zusätzliche Benutzerdaten', pOff: 'Firmware mit Versatz-Adresse',
      pKey: 'Updater sendet zusätzlichen Schlüsselblock', pPw: 'Updater nutzt Download-Passwort',
      pBind: 'Updater ist an Rechner/Seriennummern gebunden', pF5: 'Zusätzlicher Datenblock (f5)',
      unsup: 'Nicht unterstützte Einstellung: {0}', badReply: 'Ungültige Antwort vom Bootloader',
      badInfo: 'Unerwartete Chip-Antwort', chipInfo: 'Chip-ID 0x{0}, Bootloader {1}',
      wrongChip: 'Falscher Chip (0x{0}), erwartet 0x{1}', setupNo: 'Setup abgelehnt',
      pwNeeded: 'Chip verlangt ein Download-Passwort – abgebrochen, nichts wurde gelöscht.',
      prepNo: 'Vorbereitung abgelehnt', erasing: 'Lösche Flash …', pErase: 'Lösche', eraseFail: 'Löschen fehlgeschlagen',
      uid: 'MCU-UID ', writeFail: 'Schreiben bei 0x{0} fehlgeschlagen', pWrite: 'Schreibe',
      doneBytes: 'Fertig – {0} Bytes geschrieben.', pDone: 'Fertig',
    },
    en: {
      noMz: 'Not a Windows EXE (MZ header missing).', noPe: 'Not a valid PE file.', rva: 'RVA outside of sections',
      noRc: 'No RCDATA resource in the EXE.', noRcId: 'RCDATA #{0} not found.',
      noStc: 'Unknown format: decrypted data does not start with "STC".',
      badRec: 'Corrupt record at {0}', badSum: 'Checksum error in record 0x{0}', missRec: 'Record 0x{0} is missing.',
      pChip: 'chip ID 0x{0} (expected STC8H8K64U, 0xF784)', pOpt: 'updater writes hardware options',
      pTrim: 'updater stores clock trim values in program memory', pSer: 'updater writes serial numbers/IDs',
      pUser: 'updater writes extra user data', pOff: 'firmware with address offset',
      pKey: 'updater sends an extra key block', pPw: 'updater uses a download password',
      pBind: 'updater is bound to a computer/serial numbers', pF5: 'extra data block (f5)',
      unsup: 'Unsupported setting: {0}', badReply: 'Invalid reply from bootloader',
      badInfo: 'Unexpected chip reply', chipInfo: 'Chip ID 0x{0}, bootloader {1}',
      wrongChip: 'Wrong chip (0x{0}), expected 0x{1}', setupNo: 'Setup rejected',
      pwNeeded: 'Chip requires a download password – aborted, nothing was erased.',
      prepNo: 'Preparation rejected', erasing: 'Erasing flash …', pErase: 'Erasing', eraseFail: 'Erase failed',
      uid: 'MCU UID ', writeFail: 'Write failed at 0x{0}', pWrite: 'Writing',
      doneBytes: 'Done – {0} bytes written.', pDone: 'Done',
    },
  };
  let LANG = 'de';
  function setLang(l) { LANG = MSG[l] ? l : 'en'; }
  function L(key, ...a) { return (MSG[LANG][key] || key).replace(/\{(\d)\}/g, (m, i) => a[i]); }

  const SBOX_HEX =
    '535443b2d1ce3d7046a16a393b145cb60534c4696cb84be410d51a5aa0b1c1f8' +
    '8f38e1284596b9bf4cf9647c1eaa21151c9006ddc749985979a4743f9b034a56' +
    '180493b31df0f55debd2c9e8ac729aa52b7d2507622e4f9f88529da7898c19be' +
    '6016f70ba6c5990c9ea2c0b4718aa8fb80767ae7e685ef6f130a0d295ff3bbfd' +
    'd68d2c7720ff847e24e536580fea816861e397cc1109b7270195f13a9cdacb12' +
    '63f4f24123d486aeb01b0e82c62d87db1755bc3102442a2fec91ab48ede9dcd7' +
    'cf83c830420851374ee032fa4d00d36540f6af75479457d9df5b8eeebd3e67ca' +
    'de229233add05e358b6da9b5786b263c666e73a3c2fed8fcba1f507f7bcde2c3';
  const SBOX = new Uint8Array(256);
  for (let i = 0; i < 256; i++) SBOX[i] = parseInt(SBOX_HEX.substr(i * 2, 2), 16);

  function decryptResource(src) {
    const out = new Uint8Array(src.length);
    let k = 0x4c, s = 0;
    for (let i = 0; i < src.length; i++) {
      const v = SBOX[((SBOX[src[i]] ^ SBOX[k]) + SBOX[(k + 1) & 255]) & 255];
      out[i] = v;
      k = ((v ^ k) + s) & 255;
      s = (s + 1) & 255;
    }
    return out;
  }

  // ---- PE parsing: find RT_RCDATA (10) / id 1 ----
  function findRcdata(buf, wantId) {
    const dv = new DataView(buf.buffer, buf.byteOffset, buf.byteLength);
    if (dv.getUint16(0, true) !== 0x5a4d) throw new Error(L('noMz'));
    const pe = dv.getUint32(0x3c, true);
    if (dv.getUint32(pe, true) !== 0x4550) throw new Error(L('noPe'));
    const nsec = dv.getUint16(pe + 6, true);
    const optSize = dv.getUint16(pe + 20, true);
    const opt = pe + 24;
    const magic = dv.getUint16(opt, true);
    const ddOff = opt + (magic === 0x20b ? 112 : 96);
    const resRva = dv.getUint32(ddOff + 2 * 8, true);
    const secs = [];
    for (let i = 0; i < nsec; i++) {
      const o = opt + optSize + i * 40;
      secs.push({ va: dv.getUint32(o + 12, true), vsize: dv.getUint32(o + 8, true),
                  raw: dv.getUint32(o + 20, true), rsize: dv.getUint32(o + 16, true) });
    }
    const rva2off = (rva) => {
      for (const s of secs) if (rva >= s.va && rva < s.va + Math.max(s.vsize, s.rsize)) return rva - s.va + s.raw;
      throw new Error(L('rva'));
    };
    const base = rva2off(resRva);
    const dir = (off) => {
      const n = dv.getUint16(off + 12, true) + dv.getUint16(off + 14, true);
      const ents = [];
      for (let i = 0; i < n; i++) {
        const e = off + 16 + i * 8;
        ents.push({ id: dv.getUint32(e, true), off: dv.getUint32(e + 4, true) });
      }
      return ents;
    };
    const t = dir(base).find((e) => e.id === 10);
    if (!t) throw new Error(L('noRc'));
    const n = dir(base + (t.off & 0x7fffffff)).find((e) => e.id === wantId);
    if (!n) throw new Error(L('noRcId', wantId));
    const l = dir(base + (n.off & 0x7fffffff))[0];
    const de = base + (l.off & 0x7fffffff);
    const off = rva2off(dv.getUint32(de, true));
    const size = dv.getUint32(de + 4, true);
    return buf.subarray(off, off + size);
  }

  // ---- STC project container (TLV records "p" <tag> <x> <len32> value, byte sum 0) ----
  function parseProject(dec) {
    if (!(dec[0] === 0x53 && dec[1] === 0x54 && dec[2] === 0x43 && dec[3] === 0)) {
      throw new Error(L('noStc'));
    }
    const dv = new DataView(dec.buffer, dec.byteOffset, dec.byteLength);
    const tags = {};
    let i = 4;
    while (i + 8 <= dec.length && dec[i] === 0x70) {
      const tag = dec[i + 1];
      const len = dv.getUint32(i + 4, true);
      if (i + 8 + len > dec.length) throw new Error(L('badRec', i));
      let sum = 0;
      for (let j = i; j < i + 8 + len; j++) sum = (sum + dec[j]) & 255;
      if (sum !== 0) throw new Error(L('badSum', tag.toString(16)));
      if (tag === 0) break;
      tags[tag] = dec.subarray(i + 8, i + 8 + len);
      i += 8 + len;
    }
    return tags;
  }

  function cstrings(bytes) {
    const out = [];
    let s = 0;
    for (let i = 0; i <= bytes.length; i++) {
      if (i === bytes.length || bytes[i] === 0) {
        out.push(new TextDecoder('latin1').decode(bytes.subarray(s, i)));
        s = i + 1;
      }
    }
    return out;
  }

  // Builds everything the download needs and refuses any setting this tool
  // does not reproduce exactly like the Windows updater.
  function loadUpdater(exeBytes) {
    const raw = findRcdata(exeBytes, 1);
    const dec = decryptResource(raw);
    const t = parseProject(dec);
    const need = (k) => { if (!t[k]) throw new Error(L('missRec', k.toString(16))); return t[k]; };
    const u32 = (b, o) => (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0;
    const strs = t[0xfc] ? cstrings(t[0xfc]) : [];
    const fw = need(0xff);
    const chipId = need(0x10)[0] | (need(0x10)[1] << 8);
    const opts = need(0x11);
    const encrypted = need(0x15)[0] !== 0;
    const t13 = t[0x13] || new Uint8Array(0);
    const t18 = t[0x18] || new Uint8Array(1);
    const t23 = t[0x23] || new Uint8Array(5);
    const eep = t[0xfe] || new Uint8Array(0);
    const extra = t[0xf5] || new Uint8Array(0);
    const problems = [];
    if (chipId !== 0xf784) problems.push(L('pChip', chipId.toString(16)));
    if (opts[15] & 0x80) problems.push(L('pOpt'));
    if (opts[15] & 0x02) problems.push(L('pTrim'));
    if (t13.length && (t13[0] || t13[0x29])) problems.push(L('pSer'));
    if (t18[0]) problems.push(L('pUser'));
    if (t23[0]) problems.push(L('pOff'));
    if (t[0xfd]) problems.push(L('pKey'));
    if (t[0x1a] || t[0x1b]) problems.push(L('pPw'));
    if (strs[7] || strs[8]) problems.push(L('pBind'));
    if (extra.length) problems.push(L('pF5'));
    if (problems.length) throw new Error(L('unsup', problems.join('; ')));

    // Program image as the updater builds it: firmware, then EEPROM block at
    // tag 0x22 offset, padded with 0xFF to a 512-byte boundary.
    let size = fw.length;
    const eepOff = t[0x22] ? u32(t[0x22], 0) : 0;
    if (eep.length) size = eepOff + eep.length;
    size = Math.ceil(size / 512) * 512;
    const image = new Uint8Array(size).fill(0xff);
    image.set(fw, 0);
    if (eep.length) image.set(eep, eepOff);

    const version = t[0x01] ? cstrings(t[0x01])[0] : '';
    const srcName = t[0x24] ? cstrings(t[0x24])[0] : '';
    return {
      title: strs[1] || 'Firmware', chipName: strs[9] || 'STC8H8K64U', chipId, encrypted,
      instructions: strs[4] || '', image, firmwareLength: fw.length, ispVersion: version,
      sourceFile: srcName.split('\\').pop(),
    };
  }

  // ---- STC USB-HID bootloader protocol ----
  const VID = 0x34bf, PID = 0x1001, REPORT = 64;

  function frame(payload) {
    const n = payload.length;
    const f = new Uint8Array(n + 8);
    f[0] = 0x46; f[1] = 0xb9; f[2] = 0x6a; f[3] = 0x00; f[4] = (n + 6) & 255;
    f.set(payload, 5);
    let sum = 0;
    for (let i = 2; i < n + 5; i++) sum += f[i];
    f[n + 5] = (sum >> 8) & 255; f[n + 6] = sum & 255; f[n + 7] = 0x16;
    return f;
  }

  function parseReply(rep) {
    let i = 0;
    while (i + 2 < rep.length && !(rep[i] === 0x46 && rep[i + 1] === 0xb9 && rep[i + 2] === 0x68)) i++;
    const f = rep.subarray(i);
    if (f.length < 8 || f[2] !== 0x68 || f[3] !== 0) return null;
    const len = f[4];
    if (len < 6 || len + 2 > f.length) return null;
    let sum = 0;
    for (let j = 2; j < len - 1; j++) sum += f[j];
    if (f[len - 1] !== ((sum >> 8) & 255) || f[len] !== (sum & 255) || f[len + 1] !== 0x16) return null;
    return f.slice(5, len - 1);
  }

  class Programmer {
    // transport: { send(Uint8Array(64)) -> Promise, recv(timeoutMs) -> Promise<Uint8Array> }
    constructor(transport, log) { this.t = transport; this.log = log || (() => {}); }

    async xfer(payload, timeout) {
      const f = frame(payload);
      for (let o = 0; o < f.length; o += REPORT) {
        const r = new Uint8Array(REPORT);
        r.set(f.subarray(o, o + REPORT));
        await this.t.send(r);
      }
      const rep = await this.t.recv(timeout || 3000);
      const p = parseReply(rep);
      if (!p) throw new Error(L('badReply'));
      return p;
    }

    async flash(img, onProgress) {
      const prog = onProgress || (() => {});
      // 1. Handshake / chip info
      const info = await this.xfer(Uint8Array.of(0x00));
      if (info.length < 23 || info[0] !== 0x00) throw new Error(L('badInfo'));
      const id = (info[20] << 8) | info[21];
      const ver = info[17], minor = info[22];
      this.log(L('chipInfo', id.toString(16).toUpperCase(), (ver >> 4) + '.' + (ver & 15) + '.' + (minor & 15) + String.fromCharCode(info[18] || 32)));
      if (id !== img.chipId) throw new Error(L('wrongChip', id.toString(16), img.chipId.toString(16)));
      // 2. Baud/setup (dummy on USB)
      let r = await this.xfer(Uint8Array.of(0x01, 0, 0, 0, 0, 0, 0, 0x80));
      if (r.length !== 1 || r[0] !== 0x01) throw new Error(L('setupNo'));
      // 3. Prepare
      r = await this.xfer(Uint8Array.of(0x05, 0x00, 0x00, 0x5a, 0xa5));
      if (r.length === 2 && (r[0] === 0x0e || r[0] === 0x0f)) throw new Error(L('pwNeeded'));
      if (r.length !== 1 || r[0] !== 0x05) throw new Error(L('prepNo'));
      // 4. Erase
      const size = img.image.length;
      const flashSize = 65024;
      const erase = Uint8Array.of(0x03, 0x00, 0x00, 0x5a, 0xa5);
      const legacy = ver < 0x73 || (ver === 0x73 && minor < 0x0d) || (ver === 0x74 && minor < 3);
      const base = legacy ? flashSize : (info[16] & 0xfe) * 256;
      if (base < size) erase[1] = ((size - base) + 0x1ff) >> 9;
      this.log(L('erasing'));
      prog(0, L('pErase'));
      const waitMs = (((flashSize + 0x1ff) >> 9) + erase[1]) * 10;
      r = await this.xfer(erase, waitMs + 5000);
      if (r.length !== 8 || r[0] !== 0x03) throw new Error(L('eraseFail'));
      this.log(L('uid') + Array.from(r.subarray(1, 8), (b) => b.toString(16).padStart(2, '0')).join('').toUpperCase());
      // 5. Write 128-byte blocks
      let cmd = (img.encrypted ? 0x80 : 0) + 0x22;
      const newAddr = ver >= 0x75;
      for (let a = 0; a < size; a += 128) {
        if (a === 0) cmd |= 0x20; else cmd &= 0xdf;
        cmd = a < 0x10000 ? (cmd | 0x10) : (cmd & 0xef);
        const blk = img.image.subarray(a, a + 128);
        if (!blk.every((b) => b === 0xff)) {
          const p = new Uint8Array(5 + 128).fill(0xff);
          p[0] = cmd; p[1] = (a >> 8) & 255; p[2] = a & 255;
          if (newAddr) { p[3] = (a >>> 24) & 255; p[4] = (a >> 16) & 255; } else { p[3] = 0x5a; p[4] = 0xa5; }
          p.set(blk, 5);
          r = await this.xfer(p);
          if (r.length !== 2 || r[0] !== (cmd & 0x0f) || r[1] !== 0x54) throw new Error(L('writeFail', a.toString(16)));
        }
        prog(Math.min(1, (a + 128) / size), L('pWrite'));
      }
      // 6. Leave bootloader
      await this.finish();
      this.log(L('doneBytes', size));
      prog(1, L('pDone'));
    }

    async finish() {
      const f = frame(Uint8Array.of(0xff));
      const rpt = new Uint8Array(REPORT); rpt.set(f);
      try { await this.t.send(rpt); } catch (e) { /* device may reset */ }
    }
  }

  const api = { setLang, L, decryptResource, findRcdata, parseProject, loadUpdater, frame, parseReply, Programmer, VID, PID, REPORT };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else root.WhoopCore = api;
})(typeof self !== 'undefined' ? self : this);
