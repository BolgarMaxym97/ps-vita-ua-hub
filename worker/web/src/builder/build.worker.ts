// Builds the translation package in the background (src/validate/package.ts describes it): for
// each edition of the game, each file of the author's rePatch folder against the game's own file
// with the same path - in the update first, then in the game. A file the game has becomes a VCDIFF
// delta (xdelta3, the same code the console decodes with), decoded straight back and compared;
// one the game does not have goes in whole; one identical to the game's is left out. Then the zip,
// checked with the same rules as the Worker and the GitHub Action.
// Files are read piece by piece with FileReaderSync, so a game of several GB never sits in memory.

import { zipSync, type Zippable } from "fflate";
import { expand } from "./archive";
import { sniff } from "../../../src/validate/content";
import { checkPackage, entryName, FORBIDDEN_EXTENSIONS, human, LIMITS, PATH, type Issue, type Manifest, type ManifestFile } from "../../../src/validate/package";
import { readDirectory } from "../../../src/validate/zip";
import { loadXdelta, type ByteSource, type Xdelta } from "./xdelta";
import type { BuildRequest, BuildResult, FromWorker } from "./protocol";

// Workers only, so not in the "dom" lib this project compiles against.
declare class FileReaderSync {
  readAsArrayBuffer(blob: Blob): ArrayBuffer;
}
const reader = new FileReaderSync();

function source(file: Blob): ByteSource {
  return { size: file.size, read: (offset, length) => new Uint8Array(reader.readAsArrayBuffer(file.slice(offset, offset + length))) };
}

function post(message: FromWorker) {
  (self as unknown as Worker).postMessage(message);
}

async function sha256(bytes: Uint8Array): Promise<string> {
  const digest = await crypto.subtle.digest("SHA-256", bytes as Uint8Array<ArrayBuffer>);
  return Array.from(new Uint8Array(digest), (b) => b.toString(16).padStart(2, "0")).join("");
}

let xdelta: Promise<Xdelta> | null = null;

self.onmessage = async (event: MessageEvent<BuildRequest>) => {
  try {
    post({ type: "done", result: await build(event.data) });
  } catch (e) {
    post({ type: "failed", message: e instanceof Error ? e.message : String(e) });
  }
};

async function build(request: BuildRequest): Promise<BuildResult> {
  xdelta ??= loadXdelta();
  const xd = await xdelta;
  const issues: Issue[] = [];
  const manifest: Manifest = { format: 1, variants: [] };
  const zip: Zippable = {};
  const skipped: string[] = [];

  // Every byte to go through, for one progress bar: each translated file once, the original of each
  // delta three times (its sha256, the delta, the check).
  const total = request.editions.reduce(
    (n, e) => n + e.repatch.reduce((m, [path, file]) => m + file.size + 3 * ((e.patch.get(path) ?? e.app.get(path))?.size ?? 0), 0),
    0,
  );
  let done = 0;
  let payloadSize = 0;
  const step = (label: string) => (n: number) => post({ type: "progress", label, done: done + n, total });

  for (const edition of request.editions) {
    const files: ManifestFile[] = [];
    const variant = { tid: edition.tid, app_ver: edition.app_ver, region: edition.region };
    for (const [path, translated] of edition.repatch) {
      const where = `${edition.tid} ${path}`;
      if (!PATH.test(path) || path.includes("..")) {
        issues.push({ level: "error", code: "BAD_PATH", message: `«${path}»: у шляху лише латинські літери, цифри, пробіл і _ . + -. У грі таких імен не буває: це не файл гри.` });
        continue;
      }
      if (FORBIDDEN_EXTENSIONS.some((ext) => path.toLowerCase().endsWith(ext))) {
        issues.push({ level: "error", code: "FORBIDDEN_TYPE", message: `«${path}»: програми й модулі гри (SELF, SUPRX, ...) у перекладі заборонені.` });
        continue;
      }
      const fromPatch = edition.patch.get(path);
      const original = fromPatch ?? edition.app.get(path);
      if (!original) payloadSize += translated.size;
      if (payloadSize > LIMITS.unpacked) throw new Error(where + " перевищує ліміт нових файлів. Перевірте оригінал.");
      if ("data" in translated) step("Розпаковуємо " + path)(0);
      const target = source("data" in translated ? await expand(translated) : translated);
      const dstSha = xd.sha256(target, step(`Читаємо ${path}`));
      done += translated.size;

      if (!original) {
        const bytes = target.read(0, translated.size);
        const format = sniff(bytes);
        if (format) issues.push({ level: "error", code: "FORBIDDEN_FORMAT", message: `${where} — це ${format}. Програми в перекладі заборонені.` });
        files.push({ path, kind: "new", dst: { size: translated.size, sha256: dstSha }, size: translated.size, sha256: dstSha });
        zip[entryName(variant, { path, kind: "new" })] = [bytes, { level: 6 }];
        continue;
      }

      const orig = source(original);
      const srcSha = xd.sha256(orig, step(`Читаємо оригінал ${path}`));
      done += original.size;
      if (srcSha === dstSha) {
        skipped.push(path); // the same file as the game's: nothing to install
        done += 2 * original.size;
        continue;
      }
      const delta = xd.encode(orig, target, step(`Рахуємо дельту ${path}`));
      done += original.size;
      payloadSize += delta.byteLength;
      if (payloadSize > LIMITS.unpacked || delta.byteLength > request.maxBytes) {
        throw new Error("Пакет завеликий. Перевірте версію гри та наявність оновлення.");
      }
      // Back the other way, as the console will: the result must be the author's file to the byte.
      const check = xd.decode(orig, delta, step(`Перевіряємо ${path}`));
      done += original.size;
      if (check.size !== translated.size || check.sha256 !== dstSha) {
        issues.push({ level: "error", code: "DELTA_CHECK", message: `${where}: дельта не відновлює файл. Напишіть мені — це помилка сайту.` });
        continue;
      }
      files.push({
        path, kind: "delta", source: fromPatch ? "patch" : "app",
        src: { size: original.size, sha256: srcSha },
        dst: { size: translated.size, sha256: dstSha },
        size: delta.byteLength, sha256: await sha256(delta),
      });
      zip[entryName(variant, { path, kind: "delta" })] = [delta, { level: 0 }]; // already compressed
    }
    if (files.length === 0 && !issues.some((i) => i.level === "error")) {
      issues.push({ level: "error", code: "NOTHING_CHANGED", message: `${edition.tid}: усі файли з теки перекладу такі самі, як у грі. Можливо, вибрано не ту теку.` });
    }
    files.sort((a, b) => (a.path < b.path ? -1 : 1));
    manifest.variants.push({ ...variant, files });
  }

  if (issues.some((i) => i.level === "error")) return { issues, manifest, skipped, zip: null, sha256: "" };
  post({ type: "progress", label: "Пакуємо", done: total, total });
  zip["manifest.json"] = [new TextEncoder().encode(JSON.stringify(manifest, null, 1)), { level: 6 }];
  const bytes = zipSync(zip, { mtime: new Date("2026-01-01T00:00:00Z") });
  const report = await checkPackage(bytes, readDirectory(bytes), sha256);
  issues.push(...report.issues);
  if (bytes.byteLength > request.maxBytes) {
    issues.push({ level: "error", code: "PATCH_TOO_LARGE", message: `Пакет вийшов ${human(bytes.byteLength)}, а можна до ${human(request.maxBytes)}. Напишіть мені — додам вручну.` });
  }
  if (Object.keys(zip).length > LIMITS.entries) {
    issues.push({ level: "error", code: "TOO_MANY_FILES", message: `У перекладі ${Object.keys(zip).length - 1} файлів, а сайт приймає до ${LIMITS.entries - 1}. Напишіть мені — додам вручну.` });
  }
  return { issues, manifest, skipped, zip: bytes, sha256: await sha256(bytes) };
}
