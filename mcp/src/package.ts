// The package from folders: the author's rePatch/<Title ID> against the decrypted game, built by the
// same code as on the website (worker/web/src/builder/core.ts). plan() looks at the folders, run()
// builds. Only param.sfo and the files the translation has too are read from the game.

import { closeSync, openSync, readSync, statSync } from "node:fs";
import { lstat, readdir, readFile, stat } from "node:fs/promises";
import { homedir } from "node:os";
import { basename, join, resolve } from "node:path";
import { MAX_PATCH_BYTES, regionOf, type Region } from "../../worker/src/submission-form";
import { TID } from "../../worker/src/validate/package";
import { readSfo, type SfoInfo } from "../../worker/src/validate/sfo";
import { build, type InputFile } from "../../worker/web/src/builder/core";
import { JUNK } from "../../worker/web/src/builder/folders";
import type { BuildResult } from "../../worker/web/src/builder/protocol";

export interface EditionInput {
  repatch: string;
  app: string;
  patch?: string;
  region?: Region;
  new_files?: string[];
}

// One edition, ready to build. Plain data: it goes to the worker thread as it is.
export interface Planned {
  tid: string;
  title: string;
  app_ver: string;
  region: Region;
  repatch: string;
  files: string[];
  app: string;
  patch: string | null;
}

export type Progress = (p: { label: string; done: number; total: number }) => void;
export type Builder = (editions: Planned[], onProgress: Progress, signal?: AbortSignal) => Promise<BuildResult>;

const MAX_SFO = 1024 * 1024;

export function absolute(path: string): string {
  return resolve(path === "~" || path.startsWith("~/") ? join(homedir(), path.slice(2)) : path);
}

export async function plan(inputs: EditionInput[]): Promise<{ editions: Planned[]; problems: string[] }> {
  const editions: Planned[] = [];
  const problems: string[] = [];
  for (const [i, input] of inputs.entries()) {
    const said = problems.length;
    const add = (message: string) => void problems.push(`Видання ${i + 1}: ${message}`);

    const app = await game(absolute(input.app), "app", add);
    const patch = input.patch ? await game(absolute(input.patch), "patch", add) : null;
    const repatch = await translation(absolute(input.repatch), add);
    if (!app || !repatch || (input.patch && !patch)) continue;

    const { tid } = app.sfo;
    if (patch && patch.sfo.tid !== tid) add(`гра ${tid}, а оновлення — ${patch.sfo.tid}: це різні ігри.`);
    if (repatch.tid !== tid) add(`тека перекладу для ${repatch.tid}, а гра — ${tid}.`);
    if (editions.some((e) => e.tid === tid)) add(`${tid} вказано двічі.`);
    const region = input.region ?? regionOf(tid);
    if (!region) add(`${tid}: вкажіть region.`);
    if (repatch.files.length === 0) add(`${repatch.root}: тека порожня.`);

    const confirmed = new Set(input.new_files);
    const missing = repatch.files.filter((path) => !confirmed.has(path) && !fileAt(app.root, path) && !(patch && fileAt(patch.root, path)));
    if (missing.length > 0) {
      const shown = missing.slice(0, 20).join(", ") + (missing.length > 20 ? ` і ще ${missing.length - 20}` : "");
      add(`у грі немає оригіналів для ${missing.length} файлів: ${shown}. Перевірте, чи повний дамп гри й чи вказано теку оновлення (patch). Лише якщо це справді нові файли, яких у грі не було, перелічіть їх у new_files.`);
    }
    if (problems.length > said) continue;
    editions.push({
      tid, title: app.sfo.title, app_ver: (patch ?? app).sfo.appVer, region: region!,
      repatch: repatch.root, files: repatch.files, app: app.root, patch: patch?.root ?? null,
    });
  }
  return { editions, problems };
}

export function run(editions: Planned[], onProgress: Progress): Promise<BuildResult> {
  const folder = (root: string | null) => ({ get: (path: string) => (root === null ? undefined : fileAt(root, path)) });
  return build(
    {
      maxBytes: MAX_PATCH_BYTES,
      editions: editions.map((e) => ({
        tid: e.tid,
        app_ver: e.app_ver,
        region: e.region,
        repatch: e.files.map((path): [string, InputFile] => {
          const file = fileAt(e.repatch, path);
          if (!file) throw new Error(`${join(e.repatch, path)}: файл не вдалося прочитати.`);
          return [path, file];
        }),
        app: folder(e.app),
        patch: folder(e.patch),
      })),
    },
    onProgress,
  );
}

async function game(root: string, kind: "app" | "patch", add: (message: string) => void): Promise<{ root: string; sfo: SfoInfo } | null> {
  const file = join(root, "sce_sys/param.sfo");
  let bytes: Uint8Array;
  try {
    if ((await stat(file)).size > MAX_SFO) throw new Error("too big");
    bytes = new Uint8Array(await readFile(file));
  } catch {
    add(`${root}: немає sce_sys/param.sfo. Це має бути тека ${kind === "app" ? "розшифрованої гри (app/<Title ID>)" : "розшифрованого оновлення (patch/<Title ID>)"}.`);
    return null;
  }
  const sfo = readSfo(bytes);
  if (!sfo || !TID.test(sfo.tid)) {
    add(`${root}: файли зашифровані. Скопіюйте їх через VitaShell → △ → Open decrypted.`);
    return null;
  }
  if ((sfo.category === "gp") !== (kind === "patch")) {
    add(kind === "app" ? `${root}: це оновлення, а в app потрібна сама гра. Оновлення вкажіть у patch.` : `${root}: це не оновлення гри. Якщо оновлення немає, не вказуйте patch.`);
    return null;
  }
  return { root, sfo };
}

// rePatch/<Title ID>, or a folder with only that one inside.
async function translation(root: string, add: (message: string) => void): Promise<{ root: string; tid: string; files: string[] } | null> {
  try {
    if (!TID.test(basename(root))) {
      const inside = (await readdir(root)).filter((name) => !JUNK.test(name));
      if (inside.length !== 1 || !TID.test(inside[0])) {
        add(`${root}: потрібна тека rePatch/<Title ID>, названа як Title ID гри, напр. PCSB00360.`);
        return null;
      }
      root = join(root, inside[0]);
    }
    const files: string[] = [];
    await walk(root, "", files);
    return { root, tid: basename(root), files: files.sort() };
  } catch (e) {
    add(e instanceof LinkError ? e.message : `${root}: теку не вдалося прочитати.`);
    return null;
  }
}

class LinkError extends Error {}

async function walk(root: string, prefix: string, out: string[]): Promise<void> {
  for (const name of await readdir(join(root, prefix))) {
    const path = prefix + name;
    if (JUNK.test(path)) continue;
    const info = await lstat(join(root, path));
    // a link may lead out of the folder, to what nobody meant to publish
    if (info.isDirectory()) await walk(root, `${path}/`, out);
    else if (info.isFile()) out.push(path);
    else throw new LinkError(`${join(root, path)}: символьні посилання не підтримуються, покладіть сам файл.`);
  }
}

function fileAt(root: string, path: string): InputFile | undefined {
  const full = join(root, path);
  const info = statSync(full, { throwIfNoEntry: false });
  if (!info?.isFile()) return undefined;
  // Opened for each piece (4 MiB and more at a time), so nothing is left open.
  const read = (offset: number, length: number) => {
    const file = openSync(full, "r");
    try {
      const bytes = new Uint8Array(length);
      let at = 0;
      while (at < length) {
        const n = readSync(file, bytes, at, length - at, offset + at);
        if (n === 0) break;
        at += n;
      }
      return bytes.subarray(0, at);
    } finally {
      closeSync(file);
    }
  };
  return { size: info.size, open: () => ({ size: info.size, read }) };
}
