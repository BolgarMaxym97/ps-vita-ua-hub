// A homebrew program sent as a link to its VPK (a zip the console installs as an app). The GitHub
// Action downloads it to disk and reads it here through `readAt`: its directory, then
// sce_sys/param.sfo for the Title ID and name. Nothing from it is ever run.

import { inflateSync } from "fflate";
import { readSfo } from "./sfo";
import type { Issue } from "./package";
import { locateDirectory, parseDirectory, TAIL_SIZE, ZipError, type ZipEntry } from "./zip";

export interface VpkInfo {
  tid: string;
  title: string;
  appVer: string;
  entries: number;
  unpacked: number;
}

// Title ID prefixes of retail games and system apps: a VPK under one of them would install over a
// game the person owns (or a system app), so the catalog takes none.
const RETAIL = /^(?:PCS[A-Z]|NP[A-Z]{2})\d{5}$/; // cartridge games, then PSN titles
const SYSTEM = /^NPXS\d{5}$/;

export function readVpk(readAt: (offset: number, length: number) => Uint8Array, size: number): VpkInfo | string {
  let entries: ZipEntry[];
  try {
    const tail = readAt(Math.max(0, size - TAIL_SIZE), Math.min(size, TAIL_SIZE));
    const location = locateDirectory(tail, size);
    entries = parseDirectory(readAt(location.offset, location.size), location.count);
  } catch (e) {
    if (e instanceof ZipError) return `VPK — це ZIP, а цей файл не читається як ZIP (${e.message})`;
    throw e;
  }
  const byName = new Map(entries.map((e) => [e.name.replace(/^\.\//, ""), e]));
  if (!byName.has("eboot.bin")) return "у VPK немає eboot.bin";
  const sfoEntry = byName.get("sce_sys/param.sfo");
  if (!sfoEntry) return "у VPK немає sce_sys/param.sfo";
  if (sfoEntry.size > 64 * 1024) return "sce_sys/param.sfo завеликий";

  const header = readAt(sfoEntry.localOffset, 30);
  const view = new DataView(header.buffer, header.byteOffset, header.byteLength);
  if (header.byteLength < 30 || view.getUint32(0, true) !== 0x04034b50) return "VPK пошкоджений: не знайдено param.sfo";
  const start = sfoEntry.localOffset + 30 + view.getUint16(26, true) + view.getUint16(28, true);
  const packed = readAt(start, sfoEntry.compressedSize);
  let bytes: Uint8Array;
  try {
    bytes = sfoEntry.method === 0 ? packed : sfoEntry.method === 8 ? inflateSync(packed, { out: new Uint8Array(sfoEntry.size) }) : new Uint8Array();
  } catch {
    return "VPK пошкоджений: не вдалося розпакувати param.sfo";
  }
  const sfo = readSfo(bytes);
  if (!sfo || !/^[A-Z]{4}\d{5}$/.test(sfo.tid)) return "у param.sfo немає правильного TITLE_ID";
  return { tid: sfo.tid, title: sfo.title, appVer: sfo.appVer, entries: entries.length, unpacked: entries.reduce((n, e) => n + e.size, 0) };
}

export function vpkIssues(info: VpkInfo): Issue[] {
  if (SYSTEM.test(info.tid)) return [{ level: "error", code: "VPK_SYSTEM_TID", message: `Title ID ${info.tid} — це системна програма консолі.` }];
  if (RETAIL.test(info.tid)) {
    return [{ level: "error", code: "VPK_RETAIL_TID", message: `Title ID ${info.tid} — як у ліцензійної гри: програма встановилася б поверх неї. Homebrew має власний ID (напр. VITA00001).` }];
  }
  return [];
}
