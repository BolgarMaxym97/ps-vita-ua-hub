// Checks that need the bytes of a file: run by the browser on what it built and by the GitHub
// Action on what was uploaded. The Worker does not run them: unpacking up to 50 MB does not fit
// its 10 ms of CPU on the free plan.

import { inflateSync } from "fflate";
import type { Issue } from "./package";
import { dataOffset, type ZipEntry } from "./zip";

export function unpack(archive: Uint8Array, entry: ZipEntry): Uint8Array {
  const start = dataOffset(archive, entry);
  const packed = archive.subarray(start, start + entry.compressedSize);
  const bytes = entry.method === 0 ? packed : inflateSync(packed, { out: new Uint8Array(entry.size) });
  if (bytes.byteLength !== entry.size) throw new Error("розмір не збігається");
  if (crc32(bytes) !== entry.crc32) throw new Error("контрольна сума не збігається");
  return bytes;
}

// What a file really is, whatever its name says: programs and packaged games never go into a
// translation. The game's own data archives (psarc, ipk, farc, ...) are fine.
export function sniff(bytes: Uint8Array): string | null {
  const ascii = (at: number, text: string) => text.split("").every((c, i) => bytes[at + i] === c.charCodeAt(0));
  if (ascii(0, "SCE\0")) return "програма PS Vita (SELF: eboot.bin, .suprx, .skprx)";
  if (bytes[0] === 0x7f && ascii(1, "ELF")) return "програма (ELF)";
  if (bytes[0] === 0x7f && ascii(1, "PKG")) return "пакет PlayStation (PKG)";
  if (ascii(0, "MZ") && bytes.byteLength > 0x40) return "програма Windows (EXE)";
  return null;
}

export function pngSize(bytes: Uint8Array): { width: number; height: number } | null {
  const signature = [0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a];
  if (bytes.byteLength < 24 || !signature.every((b, i) => bytes[i] === b)) return null;
  if (String.fromCharCode(...bytes.subarray(12, 16)) !== "IHDR") return null;
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  return { width: view.getUint32(16), height: view.getUint32(20) };
}

// The pictures as the app shows them (docs/CATALOG.md): the LiveArea-style icon, the strip across
// the top of a game's page and screenshots as PS+START saves them. The website makes them from any
// picture the author gives, so a wrong size here means the page was bypassed.
export const IMAGES = {
  icon: { width: 128, height: 128, type: "png", maxBytes: 256 * 1024, label: "Іконка" },
  banner: { width: 960, height: 150, type: "jpg", maxBytes: 256 * 1024, label: "Банер" },
  shot: { width: 960, height: 544, type: "jpg", maxBytes: 512 * 1024, label: "Скріншот" },
} as const;

// The website's picture of a translation (box art): JPEG or PNG, any proportions.
export const WEB_IMAGE = { minSide: 300, maxSide: 1600, maxBytes: 1024 * 1024, label: "Обкладинка" } as const;

export interface PictureInfo {
  type: "jpg" | "png";
  width: number;
  height: number;
}

// Type and size from the first bytes: the PNG IHDR, or the JPEG frame header (after any APPn
// segments, so a whole file or its first 128 KB).
export function pictureInfo(bytes: Uint8Array): PictureInfo | null {
  const png = pngSize(bytes);
  if (png) return { type: "png", ...png };
  if (bytes[0] !== 0xff || bytes[1] !== 0xd8) return null;
  let at = 2;
  while (at + 4 <= bytes.byteLength) {
    if (bytes[at] !== 0xff) return null;
    const marker = bytes[at + 1];
    if (marker === 0xff) {
      at++; // fill byte
      continue;
    }
    const length = (bytes[at + 2] << 8) | bytes[at + 3];
    if (length < 2) return null;
    // SOF0..SOF15 except DHT (C4), JPG (C8) and DAC (CC): height and width follow the precision byte
    if (marker >= 0xc0 && marker <= 0xcf && marker !== 0xc4 && marker !== 0xc8 && marker !== 0xcc) {
      if (at + 9 > bytes.byteLength) return null;
      return { type: "jpg", height: (bytes[at + 5] << 8) | bytes[at + 6], width: (bytes[at + 7] << 8) | bytes[at + 8] };
    }
    if (marker === 0xda || marker === 0xd9) return null; // image data before any frame header
    at += 2 + length;
  }
  return null;
}

// `size` is the whole file's, when only its start is at hand.
export function checkWebImage(bytes: Uint8Array, size = bytes.byteLength): Issue[] {
  const { label, minSide, maxSide, maxBytes } = WEB_IMAGE;
  const info = pictureInfo(bytes);
  if (!info) return [{ level: "error", code: "NOT_PICTURE", message: `${label}: потрібен файл JPEG або PNG.` }];
  const issues: Issue[] = [];
  if (Math.min(info.width, info.height) < minSide || Math.max(info.width, info.height) > maxSide) {
    issues.push({ level: "error", code: "IMAGE_SIZE", message: `${label} ${info.width}×${info.height}: кожна сторона має бути від ${minSide} до ${maxSide} px.` });
  }
  if (size > maxBytes) issues.push({ level: "error", code: "IMAGE_TOO_LARGE", message: `${label} більша за ${maxBytes / 1024 / 1024} МБ.` });
  return issues;
}

// `label` names the picture in the messages when there are several of a kind ("Скріншот 2").
export function checkImage(kind: keyof typeof IMAGES, bytes: Uint8Array, label?: string): Issue[] {
  const spec = { ...IMAGES[kind], label: label ?? IMAGES[kind].label };
  const info = pictureInfo(bytes);
  if (!info || info.type !== spec.type) return [{ level: "error", code: "NOT_PICTURE", message: `${spec.label}: потрібен файл ${spec.type === "png" ? "PNG" : "JPEG"}.` }];
  const issues: Issue[] = [];
  if (info.width !== spec.width || info.height !== spec.height) {
    issues.push({ level: "error", code: "IMAGE_SIZE", message: `${spec.label} ${info.width}×${info.height}, а потрібно ${spec.width}×${spec.height}.` });
  }
  if (bytes.byteLength > spec.maxBytes) {
    issues.push({ level: "error", code: "IMAGE_TOO_LARGE", message: `${spec.label} більший за ${spec.maxBytes / 1024} КБ.` });
  }
  return issues;
}

const CRC_TABLE = (() => {
  const table = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    table[n] = c >>> 0;
  }
  return table;
})();

export function crc32(bytes: Uint8Array): number {
  let c = 0xffffffff;
  for (let i = 0; i < bytes.byteLength; i++) c = CRC_TABLE[(c ^ bytes[i]) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}
