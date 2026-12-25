// From what the agent passed (texts and paths) to the form and the bytes, checked on this computer
// by the rules of the website, the Worker and the GitHub Action: nothing is sent from here.

import { readFile, stat } from "node:fs/promises";
import { basename } from "node:path";
import { checkForm, formatLimit, fullVersion, slugify, uploadLimit, type UploadPart } from "../../worker/src/submission-form";
import { unpack } from "../../worker/src/validate/content";
import { checkPictures, deepCheck, emptyResult, sha256 } from "../../worker/src/validate/deep";
import { LIMITS, MANIFEST, parseManifest, type Issue } from "../../worker/src/validate/package";
import { readDirectory } from "../../worker/src/validate/zip";
import type { CatalogItem, FileRef } from "./hub";
import { absolute } from "./package";

export interface Input {
  kind: "new" | "update";
  slug?: string;
  format: "patch" | "vpk";
  title: string;
  version: string;
  authors: string;
  authors_url?: string;
  description: string;
  changelog?: string;
  text_pct?: number;
  textures_pct?: number;
  voice?: boolean;
  hint?: string;
  email?: string;
  package?: string;
  vpk_url?: string;
  icon?: string;
  banner?: string;
  screenshots?: { path: string; caption?: string }[];
  web_image?: string;
}

export interface Prepared {
  problems: string[]; // empty: it can be sent
  warnings: string[];
  tree: string;
  body: object; // for POST /v1/submissions, without the code
  files: Map<UploadPart, Uint8Array>;
}

const NOTHING = new Uint8Array();

// `picture` brings one from the catalog. `noPackage`: why there is none, already said.
export async function prepare(input: Input, catalog: CatalogItem[], picture: (ref: FileRef) => Promise<Uint8Array>, noPackage = false): Promise<Prepared> {
  const problems: string[] = [];
  const vpk = input.format === "vpk";
  const shots = input.screenshots ?? [];
  const slug = input.kind === "update" ? (input.slug ?? "") : slugify(input.title);
  const existing = catalog.find((t) => t.slug === slug);

  const files = new Map<UploadPart, Uint8Array>();
  const read = async (part: UploadPart, path: string | undefined) => {
    if (!path) return void problems.push(`${part === "patch" ? "package" : part}: вкажіть шлях до файлу.`);
    const bytes = await load(path, uploadLimit(part));
    if (typeof bytes === "string") problems.push(bytes);
    else files.set(part, bytes);
  };
  // An update may keep the catalog's icon and banner. Its screenshots and web picture stay by
  // themselves when none are sent.
  const readOrKeep = async (part: "icon" | "banner") => {
    const kept = input.kind === "update" ? existing?.[part] : null;
    if (input[part] || !kept) await read(part, input[part]);
    else files.set(part, await picture(kept));
  };
  if (!vpk && !noPackage) await read("patch", input.package);
  await readOrKeep("icon");
  await readOrKeep("banner");
  for (const [i, shot] of shots.slice(0, 6).entries()) await read(`shot${i + 1}` as UploadPart, shot.path);
  if (input.web_image) await read("web", input.web_image);

  // A file that could not be read is said above; the rest are still checked.
  const bytesOf = (part: UploadPart) => files.get(part) ?? NOTHING;
  const shotBytes = shots.slice(0, 6).map((_, i) => bytesOf(`shot${i + 1}` as UploadPart));
  const variants = files.has("patch") ? variantsOf(bytesOf("patch")) : [];
  let result = emptyResult();
  if (problems.length === 0) {
    const web = files.get("web") ?? null;
    if (files.has("patch")) result = await deepCheck(bytesOf("patch"), variants, bytesOf("icon"), bytesOf("banner"), shotBytes, web);
    else await checkPictures(result, bytesOf("icon"), bytesOf("banner"), shotBytes, web);
  }
  const text = (i: Issue) => `${i.code}: ${i.message}`;
  problems.push(...result.issues.filter((i) => i.level === "error").map(text));
  const warnings = result.issues.filter((i) => i.level !== "error").map(text);

  const declared = async (part: UploadPart) => ({ size: bytesOf(part).byteLength, sha256: await sha256(bytesOf(part)) });
  const body = {
    ...(input.kind === "update" ? { kind: "update", slug } : {}),
    agree: true, // asked for by the `submit` tool itself
    email: input.email ?? "",
    format: input.format,
    vpk_url: vpk ? (input.vpk_url ?? "") : null,
    meta: {
      title: input.title,
      version: input.version,
      authors: input.authors,
      authors_url: input.authors_url ?? "",
      description: input.description,
      changelog: input.changelog ?? "",
      text_pct: input.text_pct ?? null,
      textures_pct: input.textures_pct ?? null,
      voice: input.voice === true,
      hint: input.hint ?? "",
    },
    variants,
    files: { ...(vpk ? {} : { patch: await declared("patch") }), icon: await declared("icon"), banner: await declared("banner") },
    shots: await Promise.all(shots.map(async (s, i) => ({ ...(await declared(`shot${i + 1}` as UploadPart)), caption: s.caption ?? null }))),
    web: input.web_image ? await declared("web") : null,
  };
  const { errors } = checkForm(body);
  // of a missing file only its own problem is said; the email is asked for later than the check
  const said = new Set(["patch", "icon", "banner", "web"].filter((p) => !files.has(p as UploadPart)));
  if (variants.length === 0) said.add("variants"); // the package's own problem says why
  if (shotBytes.includes(NOTHING)) said.add("shots");
  if (input.email === undefined) said.add("email");
  problems.push(...errors.filter((e) => !said.has(e.field)).map((e) => e.message));

  if (input.kind === "new" && existing) {
    problems.push(`Переклад «${existing.title}» (${slug}) вже є в каталозі. Якщо він ваш, це оновлення: kind "update", slug "${slug}".`);
  } else if (input.kind === "update" && !existing) {
    problems.push(`Перекладу «${slug}» у каталозі немає. Знайдіть slug через find_translation.`);
  } else if (input.kind === "update" && existing) {
    if (existing.kind !== input.format) problems.push(`У каталозі це ${existing.kind}, тож і оновлення має бути ${existing.kind}.`);
    if (existing.version === fullVersion(input.version.trim())) problems.push(`Версія ${existing.version} уже в каталозі. Вкажіть нову.`);
    const now = new Set(variants.map((v) => `${v.tid} ${v.app_ver}`));
    const gone = existing.variants.map((v) => `${v.tid} ${v.app_ver}`).filter((v) => now.size > 0 && !now.has(v));
    if (gone.length > 0) warnings.push(`Видань ${gone.join(", ")} немає в новому пакеті: з каталогу вони зникнуть.`);
  }
  return { problems, warnings, tree: result.tree, body, files };
}

// The games the package's own manifest names; none when it does not read, and deepCheck says why.
function variantsOf(archive: Uint8Array) {
  try {
    const entry = readDirectory(archive).find((e) => e.name === MANIFEST);
    if (!entry || entry.size > LIMITS.manifestBytes) return [];
    const { manifest } = parseManifest(new TextDecoder().decode(unpack(archive, entry)));
    return (manifest?.variants ?? []).map(({ tid, app_ver, region }) => ({ tid, app_ver, region }));
  } catch {
    return [];
  }
}

// The size is looked at before the file is read.
async function load(path: string, limit: number): Promise<Uint8Array | string> {
  const full = absolute(path);
  try {
    const info = await stat(full);
    if (!info.isFile()) return `${full}: це не файл.`;
    if (info.size === 0) return `${full}: файл порожній.`;
    if (info.size > limit) return `${basename(full)}: ${(info.size / 1024 / 1024).toFixed(1)} МБ, а можна до ${formatLimit(limit)}.`;
    return new Uint8Array(await readFile(full));
  } catch {
    return `${full}: файл не вдалося прочитати.`;
  }
}
