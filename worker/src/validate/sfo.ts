// sce_sys/param.sfo: a game's or a program's Title ID, APP_VER and name. The same reading as the
// app's (app/core/sfo.c): little-endian header "\0PSF", a key table and a data table; only UTF-8
// string values. The upload page reads the author's game folders with it, the GitHub Action a VPK.

export function sfoStrings(bytes: Uint8Array): Map<string, string> | null {
  const len = bytes.byteLength;
  if (len < 20 || bytes[0] !== 0 || bytes[1] !== 0x50 || bytes[2] !== 0x53 || bytes[3] !== 0x46) return null;
  const view = new DataView(bytes.buffer, bytes.byteOffset, len);
  const keys = view.getUint32(8, true);
  const data = view.getUint32(12, true);
  const n = view.getUint32(16, true);
  if (keys > len || data > len || n > (len - 20) / 16) return null;
  const out = new Map<string, string>();
  const utf8 = new TextDecoder();
  for (let i = 0; i < n; i++) {
    const e = 20 + 16 * i;
    const keyAt = keys + view.getUint16(e, true);
    const format = view.getUint16(e + 2, true);
    const dataLen = view.getUint32(e + 4, true);
    const dataAt = data + view.getUint32(e + 12, true);
    if (keyAt >= len) return null;
    const keyEnd = bytes.indexOf(0, keyAt);
    if (keyEnd < 0) return null;
    if (format !== 0x0204 && format !== 0x0004) continue; // numbers: not needed here
    if (dataAt > len || dataLen > len - dataAt || dataLen === 0) return null;
    const raw = bytes.subarray(dataAt, dataAt + dataLen);
    const end = raw.indexOf(0);
    out.set(utf8.decode(bytes.subarray(keyAt, keyEnd)), utf8.decode(end < 0 ? raw : raw.subarray(0, end)));
  }
  return out;
}

export interface SfoInfo {
  tid: string; // TITLE_ID
  appVer: string; // APP_VER, "01.00"
  title: string; // TITLE as the game shows it
  category: string; // gd: game, gp: its update, ...
}

export function readSfo(bytes: Uint8Array): SfoInfo | null {
  const strings = sfoStrings(bytes);
  if (!strings) return null;
  return {
    tid: strings.get("TITLE_ID") ?? "",
    appVer: strings.get("APP_VER") ?? "",
    title: (strings.get("STITLE") || strings.get("TITLE")) ?? "",
    category: strings.get("CATEGORY") ?? "",
  };
}
