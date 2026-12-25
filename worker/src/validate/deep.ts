// The full check the GitHub Action runs on an uploaded submission (scripts/validate-submission.ts):
// the whole package (src/validate/package.ts: every file's sha256, every delta's header against
// its original and result, what new files are), then the pictures decoded and cleaned of
// metadata. Pure code on bytes, so the tests run it as it is.

import { unzlibSync } from "fflate";
import { checkImage, checkWebImage, crc32, IMAGES, pictureInfo, unpack, WEB_IMAGE } from "./content";
import { checkPackage, human, type Issue, type Manifest, type PackageFile } from "./package";
import { readDirectory, ZipError } from "./zip";

export interface Output {
  bytes: Uint8Array;
  size: number;
  sha256: string;
}

export interface DeepResult {
  ok: boolean;
  issues: Issue[];
  stats: { entries: number; unpacked: number; deltas: number; newFiles: number; resultSize: number };
  manifest: Manifest | null; // checked; null for a VPK
  files: (Output & { name: string })[]; // every package entry but manifest.json, unpacked: <TID>-<APPVER>/<path>[.vcdiff]
  icon: Output | null;
  banner: Output | null;
  shots: Output[]; // cleaned, in order; only when all of them are good
  web: (Output & { type: "jpg" | "png" }) | null; // the website's picture, cleaned; null without one
  tree: string; // for the moderator's message, at most TREE_MAX characters
  filelist: string; // every file: entry, size, sha256, what it becomes
}

export const TREE_MAX = 3500;

// `declared`: the games the form named; the package must hold exactly those.
export async function deepCheck(
  pkg: Uint8Array,
  declared: { tid: string; app_ver: string }[],
  icon: Uint8Array,
  banner: Uint8Array,
  shots: Uint8Array[] = [],
  web: Uint8Array | null = null,
): Promise<DeepResult> {
  const result = emptyResult();

  let files: PackageFile[] = [];
  try {
    const entries = readDirectory(pkg);
    const report = await checkPackage(pkg, entries, sha256);
    result.issues.push(...report.issues);
    result.manifest = report.manifest;
    files = report.files;
    result.stats.entries = entries.length;
    result.stats.unpacked = entries.reduce((n, e) => n + e.size, 0);
  } catch (e) {
    if (!(e instanceof ZipError)) throw e;
    result.issues.push({ level: "error", code: e.code, message: e.message });
  }
  if (result.manifest) {
    const found = result.manifest.variants.map((v) => `${v.tid} ${v.app_ver}`).sort().join(", ");
    const wanted = declared.map((v) => `${v.tid} ${v.app_ver}`).sort().join(", ");
    if (found !== wanted) result.issues.push({ level: "error", code: "TID_MISMATCH", message: `У пакеті видання ${found}, а в заявці — ${wanted}.` });
  }

  await checkPictures(result, icon, banner, shots, web);

  if (result.issues.some((i) => i.level === "error") || !result.manifest) return result;

  const lines: string[] = [];
  for (const f of files) {
    const data = unpack(pkg, f.entry); // checkPackage already unpacked and hashed each one
    result.files.push({ name: f.name, bytes: data, size: data.byteLength, sha256: f.file.sha256 });
    lines.push(`${f.name}\t${f.file.size}\t${f.file.sha256}\t${f.file.kind}${f.file.source ? `:${f.file.source}` : ""}\t${f.file.dst.size}\t${f.file.dst.sha256}`);
    if (f.file.kind === "delta") result.stats.deltas++;
    else result.stats.newFiles++;
    result.stats.resultSize += f.file.dst.size;
  }
  result.filelist = lines.join("\n") + "\n";
  result.tree = renderTree(result.manifest);
  result.ok = true;
  return result;
}

export function emptyResult(): DeepResult {
  return {
    ok: false,
    issues: [],
    stats: { entries: 0, unpacked: 0, deltas: 0, newFiles: 0, resultSize: 0 },
    manifest: null,
    files: [],
    icon: null,
    banner: null,
    shots: [],
    web: null,
    tree: "",
    filelist: "",
  };
}

// The pictures, checked and cleaned into `result` (icon, banner, shots, web), their problems into
// its issues. A VPK by link has only these to check here.
export async function checkPictures(
  result: DeepResult,
  icon: Uint8Array,
  banner: Uint8Array,
  shots: Uint8Array[] = [],
  web: Uint8Array | null = null,
): Promise<void> {
  const pictures: [keyof typeof IMAGES, Uint8Array, string][] = [
    ["icon", icon, IMAGES.icon.label],
    ["banner", banner, IMAGES.banner.label],
    ...shots.map((bytes, i): [keyof typeof IMAGES, Uint8Array, string] => ["shot", bytes, `Скріншот ${i + 1}`]),
  ];
  const cleanShots: Output[] = [];
  for (const [kind, bytes, label] of pictures) {
    const issues = checkImage(kind, bytes, label);
    const clean = issues.length > 0 ? null : IMAGES[kind].type === "png" ? decodePng(bytes) : cleanJpeg(bytes);
    if (typeof clean === "string") issues.push({ level: "error", code: "BROKEN_IMAGE", message: `${label}: ${clean}.` });
    result.issues.push(...issues);
    if (!(clean instanceof Uint8Array)) continue;
    const out = await output(clean);
    if (kind === "shot") cleanShots.push(out);
    else result[kind] = out;
  }
  if (cleanShots.length === shots.length) result.shots = cleanShots;
  if (web) {
    const issues = checkWebImage(web);
    const type = pictureInfo(web)?.type;
    const clean = issues.length > 0 ? null : type === "png" ? decodePng(web) : cleanJpeg(web);
    if (typeof clean === "string") issues.push({ level: "error", code: "BROKEN_IMAGE", message: `${WEB_IMAGE.label}: ${clean}.` });
    result.issues.push(...issues);
    if (clean instanceof Uint8Array && type) result.web = { ...(await output(clean)), type };
  }
}

async function output(bytes: Uint8Array): Promise<Output> {
  return { bytes, size: bytes.byteLength, sha256: await sha256(bytes) };
}

export async function sha256(bytes: Uint8Array): Promise<string> {
  const digest = await crypto.subtle.digest("SHA-256", bytes as Uint8Array<ArrayBuffer>);
  return [...new Uint8Array(digest)].map((b) => b.toString(16).padStart(2, "0")).join("");
}

// --- JPEG: the segments up to the image data must chain up to a frame header and a scan, and the
// data must end with EOI. Returns the same picture without metadata - EXIF (camera, GPS), XMP,
// Photoshop blocks, comments: only APP0 (JFIF), an ICC colour profile, and what decoding needs -
// or why it is broken. The pixels are not decoded: the browser that shows it does that.

export function cleanJpeg(bytes: Uint8Array): Uint8Array | string {
  if (bytes[0] !== 0xff || bytes[1] !== 0xd8) return "це не JPEG";
  const kept: Uint8Array[] = [bytes.subarray(0, 2)];
  let at = 2;
  let frame = false;
  while (at + 4 <= bytes.byteLength) {
    if (bytes[at] !== 0xff) return "пошкоджена структура файлу";
    const marker = bytes[at + 1];
    if (marker === 0xff) {
      at++;
      continue;
    }
    const length = (bytes[at + 2] << 8) | bytes[at + 3];
    if (length < 2 || at + 2 + length > bytes.byteLength) return "файл обрізаний";
    const segment = bytes.subarray(at, at + 2 + length);
    if (marker >= 0xc0 && marker <= 0xcf && marker !== 0xc4 && marker !== 0xc8 && marker !== 0xcc) frame = true;
    if (marker === 0xda) {
      if (!frame) return "немає заголовка кадру";
      // the scan and everything after it (more scans in a progressive JPEG) up to EOI
      let end = bytes.byteLength;
      while (end > at && bytes[end - 1] !== 0xd9) end--;
      if (end - at < 4 || bytes[end - 2] !== 0xff) return "файл обрізаний (немає кінця зображення)";
      kept.push(bytes.subarray(at, end));
      const out = new Uint8Array(kept.reduce((n, k) => n + k.byteLength, 0));
      let p = 0;
      for (const k of kept) {
        out.set(k, p);
        p += k.byteLength;
      }
      return out;
    }
    const isApp = marker >= 0xe0 && marker <= 0xef;
    const icc = marker === 0xe2 && String.fromCharCode(...segment.subarray(4, 15)) === "ICC_PROFILE";
    if ((!isApp || marker === 0xe0 || icc) && marker !== 0xfe) kept.push(segment);
    at += 2 + length;
  }
  return "немає даних зображення";
}

// --- PNG: every chunk's CRC, the image data inflated to exactly the size its header promises.
// Returns the same picture with only the chunks needed to draw it (no text, EXIF or other extras),
// or why it is broken.

const KEEP = new Set(["IHDR", "PLTE", "tRNS", "IDAT", "IEND"]);
const CHANNELS: Record<number, number> = { 0: 1, 2: 3, 3: 1, 4: 2, 6: 4 };
const ADAM7 = [
  [0, 0, 8, 8],
  [4, 0, 8, 8],
  [0, 4, 4, 8],
  [2, 0, 4, 4],
  [0, 2, 2, 4],
  [1, 0, 2, 2],
  [0, 1, 1, 2],
];

export function decodePng(bytes: Uint8Array): Uint8Array | string {
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const kept: Uint8Array[] = [bytes.subarray(0, 8)];
  const idat: Uint8Array[] = [];
  let header: { width: number; height: number; depth: number; color: number; interlace: number } | null = null;
  let p = 8;
  let ended = false;
  while (p + 12 <= bytes.byteLength) {
    const length = view.getUint32(p);
    if (p + 12 + length > bytes.byteLength) return "файл обрізаний";
    const type = String.fromCharCode(...bytes.subarray(p + 4, p + 8));
    const body = bytes.subarray(p + 8, p + 8 + length);
    if (crc32(bytes.subarray(p + 4, p + 8 + length)) !== view.getUint32(p + 8 + length)) return `пошкоджений блок ${type}`;
    if (type === "IHDR") {
      header = { width: view.getUint32(p + 8), height: view.getUint32(p + 12), depth: body[8], color: body[9], interlace: body[12] };
    }
    if (type === "IDAT") idat.push(body);
    if (KEEP.has(type)) kept.push(bytes.subarray(p, p + 12 + length));
    p += 12 + length;
    if (type === "IEND") {
      ended = true;
      break;
    }
  }
  if (!header || !ended || idat.length === 0) return "неповний PNG";
  const channels = CHANNELS[header.color];
  if (!channels || ![1, 2, 4, 8, 16].includes(header.depth)) return "невідомий формат кольору";

  const joined = new Uint8Array(idat.reduce((n, c) => n + c.byteLength, 0));
  let o = 0;
  for (const chunk of idat) {
    joined.set(chunk, o);
    o += chunk.byteLength;
  }
  let raw: Uint8Array;
  try {
    raw = unzlibSync(joined);
  } catch {
    return "не вдалося розпакувати зображення";
  }
  const row = (w: number) => (w === 0 ? 0 : 1 + Math.ceil((w * channels * header!.depth) / 8));
  let expected = 0;
  if (header.interlace === 0) {
    expected = header.height * row(header.width);
  } else {
    for (const [x0, y0, dx, dy] of ADAM7) {
      const w = Math.ceil((header.width - x0) / dx);
      const h = Math.ceil((header.height - y0) / dy);
      if (w > 0 && h > 0) expected += h * row(w);
    }
  }
  if (raw.byteLength !== expected) return "дані зображення не збігаються з його розміром";

  const out = new Uint8Array(kept.reduce((n, c) => n + c.byteLength, 0));
  o = 0;
  for (const chunk of kept) {
    out.set(chunk, o);
    o += chunk.byteLength;
  }
  return out;
}

// --- the package for the moderator: each game build, then its files - what the console downloads
// and what it ends up with.

export function renderTree(manifest: Manifest): string {
  const lines: string[] = [];
  for (const v of manifest.variants) {
    const download = v.files.reduce((n, f) => n + f.size, 0);
    lines.push(`${v.tid} v${v.app_ver} ${v.region}  (${v.files.length} ${filesWord(v.files.length)}, завантаження ${human(download)})`);
    for (const f of v.files) {
      lines.push(f.kind === "delta" ? `  Δ ${f.path}  ${human(f.size)} → ${human(f.dst.size)} (з ${f.source})` : `  + ${f.path}  ${human(f.size)}`);
    }
  }
  let text = lines.join("\n");
  if (text.length > TREE_MAX) {
    const cut = text.lastIndexOf("\n", TREE_MAX - 40);
    const rest = text.slice(cut).split("\n").length - 1;
    text = `${text.slice(0, cut)}\n… ще ${rest} рядків у filelist.txt`;
  }
  return text;
}

function filesWord(n: number): string {
  const d = n % 10;
  const dd = n % 100;
  if (d === 1 && dd !== 11) return "файл";
  if (d >= 2 && d <= 4 && (dd < 12 || dd > 14)) return "файли";
  return "файлів";
}
