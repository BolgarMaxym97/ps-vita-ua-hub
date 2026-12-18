// A translation package: what the upload page builds from the author's rePatch folder and game
// (web/src/builder/), or tools/make-vita-variant.py --package builds by hand. One zip:
//
//   manifest.json                          the variants and their files, as the catalog lists them
//   <TID>-<APPVER digits>/<path>.vcdiff    a delta: the console rebuilds <path> from its own game
//   <TID>-<APPVER digits>/<path>           a new file the game does not have
//
// <TID>-<APPVER digits>/<path>[.vcdiff] is also the end of the file's R2 key
// (<slug>/<version>/<TID>-<APPVER digits>/<path>[.vcdiff], src/files.ts), so publishing copies
// each entry under it. The same rules run in the browser, in the Worker (the list of entries only:
// checkStructure) and in the GitHub Action (everything: checkPackage).

import { readVcdiff } from "./vcdiff";
import { sniff, unpack } from "./content";
import type { ZipEntry } from "./zip";

export interface Issue {
  level: "error" | "warning";
  code: string;
  message: string;
}

export const REGIONS = ["EU", "US", "JP", "ASIA"] as const;
export type Region = (typeof REGIONS)[number];

export interface ManifestFile {
  path: string; // under ux0:rePatch/<TID>/, as inside the game
  kind: "delta" | "new";
  source?: "app" | "patch"; // delta: which original it is built from
  src?: { size: number; sha256: string }; // delta: that original
  dst: { size: number; sha256: string }; // the file the console ends up with
  size: number; // what is downloaded: the delta, or the new file itself
  sha256: string;
}

export interface ManifestVariant {
  tid: string;
  app_ver: string;
  region: Region;
  files: ManifestFile[];
}

export interface Manifest {
  format: 1;
  variants: ManifestVariant[];
}

export const MANIFEST = "manifest.json";

export const LIMITS = {
  // Publishing copies every file in R2 with a read and a write, and a Worker gets 1000 such calls
  // per request: 300 leaves room. The 4 translations in the catalog have 2 to 24.
  entries: 300,
  variants: 8,
  filesPerVariant: 300,
  unpacked: 200 * 1024 * 1024, // what the package unpacks to; deltas are small, new files are the author's own
  ratio: 100, // a file may unpack to at most 100x its packed size: past that it is a zip bomb
  pathBytes: 200, // the app builds ux0:rePatch/<TID>/<path>.part in 512 bytes
  fileSize: 0xffffffff, // the original or the result, as the app's catalog keeps it
  manifestBytes: 1024 * 1024,
} as const;

// Above these the moderator is told to look: a delta nearly as big as its result means the
// original the author gave was another file (often still encrypted), and a large new file may be
// the game's own data rather than the translation.
export const WARN = {
  deltaShare: 0.5,
  deltaMinDst: 1024 * 1024,
  newFile: 20 * 1024 * 1024,
} as const;

export const TID = /^[A-Z]{4}\d{5}$/;
export const APP_VER = /^\d\d\.\d\d$/;
// src/files.ts PATH: segments of plain characters, no leading dot.
export const PATH = /^[A-Za-z0-9_][A-Za-z0-9_.+ -]*(?:\/[A-Za-z0-9_][A-Za-z0-9_.+ -]*)*$/;
const SHA256 = /^[0-9a-f]{64}$/;
const FOLDER = /^([A-Z]{4}\d{5})-(\d{4})\/(.+)$/;
// Programs and packaged games: never part of a translation, whatever is inside.
export const FORBIDDEN_EXTENSIONS = [".self", ".suprx", ".skprx", ".vpk", ".pkg", ".elf", ".exe", ".velf"];
// Allowed, but the moderator looks: they change the game's code or how the system starts it.
const SENSITIVE = /^(?:eboot\.bin$|sce_module\/|sce_sys\/)/i;

const utf8 = new TextEncoder();

export function folderOf(variant: { tid: string; app_ver: string }): string {
  return `${variant.tid}-${variant.app_ver.replace(".", "")}`;
}

export function entryName(variant: { tid: string; app_ver: string }, file: { path: string; kind: string }): string {
  return `${folderOf(variant)}/${file.path}${file.kind === "delta" ? ".vcdiff" : ""}`;
}

export interface StructureReport {
  issues: Issue[];
  manifest: ZipEntry | null;
  folders: string[]; // <TID>-<APPVER digits>, sorted
  entryCount: number;
  unpackedSize: number;
}

// The rules on the list of entries alone (no file is unpacked): what the Worker can afford.
export function checkStructure(entries: ZipEntry[]): StructureReport {
  const issues: Issue[] = [];
  const error = (code: string, message: string) => issues.push({ level: "error", code, message });
  const seen = new Map<string, string>();
  const folders = new Set<string>();
  const outside: string[] = [];
  let manifest: ZipEntry | null = null;
  let unpackedSize = 0;

  if (entries.length > LIMITS.entries) error("TOO_MANY_FILES", `У пакеті ${entries.length} записів, а можна не більше ${LIMITS.entries}.`);

  for (const entry of entries) {
    const name = entry.name;
    if (!safeName(name)) {
      error("UNSAFE_PATH", `Небезпечний шлях у пакеті: «${name}».`);
      continue;
    }
    if (isSymlink(entry)) {
      error("SYMLINK", `Символьні посилання заборонені: «${name}».`);
      continue;
    }
    if (name.endsWith("/")) continue;

    const folded = name.toLowerCase(); // the memory card ignores case: Abc and abc are one file
    const clash = seen.get(folded);
    if (clash !== undefined) {
      error("DUPLICATE", `Файли «${clash}» і «${name}» на картці пам'яті стали б одним файлом.`);
      continue;
    }
    seen.set(folded, name);

    if (entry.flags & 1) error("ENCRYPTED", `Файл «${name}» зашифрований. Пакет має бути без пароля.`);
    if (entry.method !== 0 && entry.method !== 8) error("METHOD", `Файл «${name}» стиснутий непідтримуваним способом (потрібен Deflate).`);
    if (entry.size > Math.max(entry.compressedSize, 1) * LIMITS.ratio) error("ZIP_BOMB", `Файл «${name}» підозріло сильно стиснутий.`);
    unpackedSize += entry.size;

    if (name === MANIFEST) {
      manifest = entry;
      if (entry.size > LIMITS.manifestBytes) error("MANIFEST_TOO_LARGE", "manifest.json більший за 1 МБ.");
      continue;
    }
    const match = FOLDER.exec(name);
    if (!match) {
      outside.push(name);
      continue;
    }
    const path = match[3].replace(/\.vcdiff$/, "");
    if (FORBIDDEN_EXTENSIONS.some((ext) => path.toLowerCase().endsWith(ext))) {
      error("FORBIDDEN_TYPE", `«${path}»: програми й пакети ігор (SELF, SUPRX, VPK, PKG...) у перекладі заборонені.`);
      continue;
    }
    if (!PATH.test(path) || path.includes("..")) {
      error("BAD_PATH", `«${path}»: у шляху лише латинські літери, цифри, пробіл і _ . + -, без крапки на початку.`);
      continue;
    }
    if (utf8.encode(path).byteLength > LIMITS.pathBytes) error("PATH_TOO_LONG", `Шлях «${path}» задовгий: до ${LIMITS.pathBytes} байт.`);
    folders.add(`${match[1]}-${match[2]}`);
  }

  if (unpackedSize > LIMITS.unpacked) error("UNPACKED_TOO_LARGE", `Розпакований пакет більший за ${LIMITS.unpacked / 1024 / 1024} МБ.`);
  if (outside.length > 0) {
    const shown = outside.slice(0, 3).map((n) => `«${n}»`).join(", ");
    const more = outside.length > 3 ? ` і ще ${outside.length - 3}` : "";
    error("NOT_A_PACKAGE", `${shown}${more}: це не пакет перекладу. Зберіть його на сторінці «Додати переклад» або скриптом make-vita-variant.py --package.`);
  } else if (!manifest && issues.length === 0) {
    error("NO_MANIFEST", "У пакеті немає manifest.json. Зберіть його на сторінці «Додати переклад» або скриптом make-vita-variant.py --package.");
  }
  if (folders.size === 0 && issues.length === 0) error("EMPTY", "У пакеті немає жодного файлу перекладу.");

  return { issues, manifest, folders: [...folders].sort(), entryCount: entries.length, unpackedSize };
}

// manifest.json, as the page and the script write it; issues name what is wrong.
export function parseManifest(text: string): { manifest: Manifest | null; issues: Issue[] } {
  const issues: Issue[] = [];
  const error = (code: string, message: string) => issues.push({ level: "error", code, message });
  let raw: unknown;
  try {
    raw = JSON.parse(text);
  } catch {
    return { manifest: null, issues: [{ level: "error", code: "BAD_MANIFEST", message: "manifest.json — не JSON." }] };
  }
  const body = (isObject(raw) ? raw : {}) as Record<string, unknown>;
  if (body.format !== 1) error("BAD_MANIFEST", "manifest.json: невідома версія формату (потрібно \"format\": 1).");
  const rawVariants = Array.isArray(body.variants) ? body.variants : [];
  if (rawVariants.length === 0 || rawVariants.length > LIMITS.variants) error("BAD_MANIFEST", `manifest.json: від 1 до ${LIMITS.variants} видань гри.`);

  const variants: ManifestVariant[] = [];
  const seenVariants = new Set<string>();
  for (const [i, v] of rawVariants.slice(0, LIMITS.variants).entries()) {
    const item = (isObject(v) ? v : {}) as Record<string, unknown>;
    const where = `видання ${i + 1}`;
    const tid = item.tid;
    const appVer = item.app_ver;
    const region = item.region;
    if (typeof tid !== "string" || !TID.test(tid)) {
      error("BAD_TID", `${where}: Title ID має бути як PCSB00360.`);
      continue;
    }
    if (typeof appVer !== "string" || !APP_VER.test(appVer)) {
      error("BAD_APP_VER", `${tid}: версія гри має бути як 01.01.`);
      continue;
    }
    if (typeof region !== "string" || !(REGIONS as readonly string[]).includes(region)) {
      error("BAD_REGION", `${tid}: регіон — EU, US, JP або ASIA.`);
      continue;
    }
    const key = `${tid} ${appVer}`;
    if (seenVariants.has(key)) {
      error("DUPLICATE_VARIANT", `${tid} версії ${appVer} вказано двічі.`);
      continue;
    }
    seenVariants.add(key);

    const rawFiles = Array.isArray(item.files) ? item.files : [];
    if (rawFiles.length === 0 || rawFiles.length > LIMITS.filesPerVariant) {
      error("BAD_MANIFEST", `${tid}: від 1 до ${LIMITS.filesPerVariant} файлів.`);
      continue;
    }
    const files: ManifestFile[] = [];
    const seenPaths = new Set<string>();
    for (const f of rawFiles) {
      const file = parseFile(f);
      if (typeof file === "string") {
        error("BAD_FILE", `${tid}: ${file}`);
        continue;
      }
      if (seenPaths.has(file.path.toLowerCase())) {
        error("DUPLICATE", `${tid}: файл «${file.path}» указано двічі.`);
        continue;
      }
      seenPaths.add(file.path.toLowerCase());
      files.push(file);
    }
    variants.push({ tid, app_ver: appVer, region: region as Region, files });
  }
  return { manifest: issues.length === 0 ? { format: 1, variants } : null, issues };
}

function parseFile(raw: unknown): ManifestFile | string {
  const f = (isObject(raw) ? raw : {}) as Record<string, unknown>;
  const path = f.path;
  if (typeof path !== "string" || !PATH.test(path) || path.includes("..")) return `неправильний шлях ${JSON.stringify(path)}`;
  if (utf8.encode(path).byteLength > LIMITS.pathBytes) return `шлях «${path}» задовгий`;
  if (FORBIDDEN_EXTENSIONS.some((ext) => path.toLowerCase().endsWith(ext))) return `«${path}»: програми в перекладі заборонені`;
  const dst = sized(f.dst);
  if (!dst) return `«${path}»: немає розміру чи sha256 результату`;
  if (!isSize(f.size) || f.size === 0 || typeof f.sha256 !== "string" || !SHA256.test(f.sha256)) return `«${path}»: немає розміру чи sha256 файлу`;
  if (f.kind === "new") {
    if (f.source !== undefined || f.src !== undefined) return `«${path}»: новий файл не має оригіналу`;
    if (f.size !== dst.size || f.sha256 !== dst.sha256) return `«${path}»: новий файл має збігатися з результатом`;
    return { path, kind: "new", dst, size: f.size, sha256: f.sha256 };
  }
  if (f.kind !== "delta") return `«${path}»: kind — delta або new`;
  if (f.source !== "app" && f.source !== "patch") return `«${path}»: source — app (гра) або patch (оновлення)`;
  const src = sized(f.src);
  if (!src) return `«${path}»: немає розміру чи sha256 оригіналу`;
  return { path, kind: "delta", source: f.source, src, dst, size: f.size, sha256: f.sha256 };
}

function sized(raw: unknown): { size: number; sha256: string } | null {
  if (!isObject(raw)) return null;
  const { size, sha256 } = raw as Record<string, unknown>;
  return isSize(size) && typeof sha256 === "string" && SHA256.test(sha256) ? { size, sha256 } : null;
}

function isSize(value: unknown): value is number {
  return typeof value === "number" && Number.isSafeInteger(value) && value >= 0 && value <= LIMITS.fileSize;
}

function isObject(value: unknown): value is object {
  return typeof value === "object" && value !== null && !Array.isArray(value);
}

export interface PackageFile {
  variant: ManifestVariant;
  file: ManifestFile;
  entry: ZipEntry;
  name: string; // the entry's name = the end of its R2 key
}

export interface PackageReport {
  issues: Issue[];
  manifest: Manifest | null;
  files: PackageFile[];
}

// Everything, on the whole package in memory: the manifest against the entries, every file's
// size and sha256, each delta's header against its original and result, what new files are.
export async function checkPackage(
  archive: Uint8Array,
  entries: ZipEntry[],
  sha256: (bytes: Uint8Array) => Promise<string>,
): Promise<PackageReport> {
  const structure = checkStructure(entries);
  const issues = [...structure.issues];
  const report: PackageReport = { issues, manifest: null, files: [] };
  if (issues.some((i) => i.level === "error") || !structure.manifest) return report;

  let text: string;
  try {
    text = new TextDecoder("utf-8", { fatal: true, ignoreBOM: false }).decode(unpack(archive, structure.manifest));
  } catch {
    issues.push({ level: "error", code: "BAD_MANIFEST", message: "manifest.json пошкоджений або не в UTF-8." });
    return report;
  }
  const parsed = parseManifest(text);
  issues.push(...parsed.issues);
  if (!parsed.manifest) return report;
  report.manifest = parsed.manifest;

  const byName = new Map(entries.filter((e) => !e.name.endsWith("/")).map((e) => [e.name, e]));
  const used = new Set<string>([MANIFEST]);
  for (const variant of parsed.manifest.variants) {
    for (const file of variant.files) {
      const name = entryName(variant, file);
      const entry = byName.get(name);
      if (!entry) {
        issues.push({ level: "error", code: "MISSING_FILE", message: `У пакеті немає «${name}», хоча manifest.json його називає.` });
        continue;
      }
      used.add(name);
      report.files.push({ variant, file, entry, name });
      for (const issue of await checkFile(archive, variant, file, entry, sha256)) issues.push(issue);
    }
  }
  for (const name of byName.keys()) {
    if (!used.has(name)) issues.push({ level: "error", code: "EXTRA_FILE", message: `«${name}» є в пакеті, але manifest.json його не називає.` });
  }
  return report;
}

async function checkFile(
  archive: Uint8Array,
  variant: ManifestVariant,
  file: ManifestFile,
  entry: ZipEntry,
  sha256: (bytes: Uint8Array) => Promise<string>,
): Promise<Issue[]> {
  const issues: Issue[] = [];
  const error = (code: string, message: string) => issues.push({ level: "error", code, message });
  const warning = (code: string, message: string) => issues.push({ level: "warning", code, message });
  const where = `${variant.tid} ${file.path}`;

  let bytes: Uint8Array;
  try {
    bytes = unpack(archive, entry);
  } catch (e) {
    error("BROKEN_FILE", `${where}: ${e instanceof Error ? e.message : "не вдалося розпакувати"}.`);
    return issues;
  }
  if (bytes.byteLength !== file.size || (await sha256(bytes)) !== file.sha256) {
    error("HASH_MISMATCH", `${where}: файл не збігається з manifest.json (розмір або sha256).`);
    return issues;
  }

  if (file.kind === "delta") {
    const info = readVcdiff(bytes);
    if (typeof info === "string") {
      error("BAD_DELTA", `${where}: ${info}.`);
    } else {
      if (info.targetSize !== file.dst.size) error("BAD_DELTA", `${where}: дельта будує ${info.targetSize} байт, а має ${file.dst.size}.`);
      if (info.sourceEnd > file.src!.size) error("BAD_DELTA", `${where}: дельта читає оригінал за його межами.`);
    }
    if (file.dst.size >= WARN.deltaMinDst && file.size >= file.dst.size * WARN.deltaShare) {
      warning("BIG_DELTA", `${where}: дельта майже як увесь файл (${human(file.size)} з ${human(file.dst.size)}). Можливо, оригінал був іншим або зашифрованим.`);
    }
  } else {
    const format = sniff(bytes);
    if (format) error("FORBIDDEN_FORMAT", `${where} — це ${format}. Програми в перекладі заборонені.`);
    if (file.size > WARN.newFile) warning("BIG_NEW_FILE", `${where}: новий файл на ${human(file.size)}. Модератор перевірить, що це не дані гри.`);
  }
  if (SENSITIVE.test(file.path)) {
    warning("SENSITIVE_PATH", `${where}: змінює код гри або системні файли. Модератор перевірить.`);
  }
  return issues;
}

// No absolute path, no backslash or colon, no "." or ".." part.
export function safeName(name: string): boolean {
  if (name === "" || name.startsWith("/") || name.includes("\\") || name.includes(":") || name.includes("\0")) return false;
  const parts = name.replace(/\/$/, "").split("/");
  return parts.every((part) => part !== "" && part !== "." && part !== "..");
}

function isSymlink(entry: ZipEntry): boolean {
  return entry.madeByOs === 3 && ((entry.externalAttrs >>> 16) & 0o170000) === 0o120000;
}

export function human(bytes: number): string {
  if (bytes >= 1024 * 1024) return `${(bytes / 1024 / 1024).toFixed(1)} МБ`;
  if (bytes >= 1024) return `${Math.round(bytes / 1024)} КБ`;
  return `${bytes} Б`;
}

