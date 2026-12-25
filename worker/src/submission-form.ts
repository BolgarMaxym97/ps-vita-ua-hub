// What the upload form sends, and the rules it must meet. The website runs these before it sends
// anything, the Worker again on what it receives; both show the same messages.

import { linkProblem } from "./link";
import { IMAGES, WEB_IMAGE } from "./validate/content";
import { APP_VER, REGIONS, TID, type Region } from "./validate/package";

export { REGIONS, type Region };

// The translation package the page builds (src/validate/package.ts): deltas are small, so 50 MB is
// plenty, and a request body to a free Worker may not pass 100 MB anyway.
export const MAX_PATCH_BYTES = 50 * 1024 * 1024;
// A homebrew VPK by link: the app downloads it to the memory card before installing.
export const MAX_VPK_BYTES = 1024 * 1024 * 1024;
// What a submission brings: a translation package (uploaded here) or a homebrew VPK by link to its
// author's server.
export const FORMATS = ["patch", "vpk"] as const;
export type SubmissionFormat = (typeof FORMATS)[number];

export interface SubmissionMeta {
  title: string;
  version: string; // x.y.z, as the catalog keeps it
  authors: string;
  authors_url: string | null;
  description: string;
  changelog: string | null;
  text_pct: number | null;
  textures_pct: number | null;
  voice: boolean; // has a Ukrainian voice-over
  hint: string | null; // shown on the console after the install, e.g. «У налаштуваннях гри вибери English»
}

export interface SubmissionVariant {
  tid: string;
  app_ver: string; // the APP_VER of the game build (of its update when it has one)
  region: Region;
}

export interface DeclaredFile {
  size: number;
  sha256: string;
}

export interface DeclaredShot extends DeclaredFile {
  caption: string | null;
}

export interface SubmissionForm {
  meta: SubmissionMeta;
  email: string;
  format: SubmissionFormat;
  vpk_url: string | null; // a VPK: the link; its size the Worker finds out, its Title ID the GitHub Action
  variants: SubmissionVariant[]; // a package: as its manifest.json lists them; a VPK: none
  files: { patch: DeclaredFile | null; icon: DeclaredFile; banner: DeclaredFile }; // patch: null for a VPK
  shots: DeclaredShot[]; // optional; in the order the app shows them
  web: DeclaredFile | null; // the website's picture; optional
}

export interface FieldError {
  field: string;
  message: string;
}

export const PARTS = ["patch", "icon", "banner"] as const;
export type Part = (typeof PARTS)[number];

export const PART_LIMITS: Record<Part, number> = {
  patch: MAX_PATCH_BYTES,
  icon: IMAGES.icon.maxBytes,
  banner: IMAGES.banner.maxBytes,
};

export const MAX_SHOTS = 6;
export const SHOT_PARTS = ["shot1", "shot2", "shot3", "shot4", "shot5", "shot6"] as const;
export type ShotPart = (typeof SHOT_PARTS)[number];
// Every file a submission can upload: the three it must, its screenshots and the website's picture.
export type UploadPart = Part | ShotPart | "web";

export function isShot(part: UploadPart): part is ShotPart {
  return part.startsWith("shot");
}

export function uploadLimit(part: UploadPart): number {
  if (part === "web") return WEB_IMAGE.maxBytes;
  return isShot(part) ? IMAGES.shot.maxBytes : PART_LIMITS[part];
}

// Text the app draws (captions, the hint): its font has Ukrainian and Latin letters, digits and
// common punctuation, «», …, ʼ - and no button glyphs.
const APP_TEXT = /^[A-Za-z0-9А-ЩЬЮЯҐЄІЇа-щьюяґєії ʼ'’.,:;!?()«»"…—–\-+%/№#&]*$/;
export const MAX_CAPTION = 80;
export const MAX_HINT = 120;

export function captionProblem(caption: string): string | null {
  if (caption.length > MAX_CAPTION) return `підпис до ${MAX_CAPTION} символів.`;
  if (!APP_TEXT.test(caption)) return "у підписі лише літери, цифри й звичайні розділові знаки — інших немає в шрифті застосунку.";
  return null;
}

export function hintProblem(hint: string): string | null {
  if (hint.length > MAX_HINT) return `підказка до ${MAX_HINT} символів.`;
  if (!APP_TEXT.test(hint)) return "у підказці лише літери, цифри й звичайні розділові знаки — інших немає в шрифті застосунку.";
  return null;
}

// The region a retail Title ID belongs to: PCSB/PCSF Europe, PCSA/PCSE America, PCSG/PCSC Japan,
// PCSH/PCSD Asia. Anything else: the author says.
export function regionOf(tid: string): Region | null {
  const prefix = tid.slice(0, 4);
  if (prefix === "PCSB" || prefix === "PCSF") return "EU";
  if (prefix === "PCSA" || prefix === "PCSE") return "US";
  if (prefix === "PCSG" || prefix === "PCSC") return "JP";
  if (prefix === "PCSH" || prefix === "PCSD") return "ASIA";
  return null;
}

const SHA256 = /^[0-9a-f]{64}$/;
const VERSION = /^\d{1,4}\.\d{1,4}(?:\.\d{1,4})?$/;
const EMAIL = /^[^\s@<>"',;]+@[^\s@<>"',;]+\.[^\s@<>"',;]{2,}$/;
// Control characters, zero-width ones and bidi overrides: they hide or reorder text in the catalog.
const INVISIBLE = /[\u0000-\u0008\u000B-\u001F\u007F-\u009F\u200B-\u200F\u202A-\u202E\u2060-\u2069\uFEFF]/g;

export function clean(value: unknown, multiline = false): string {
  if (typeof value !== "string") return "";
  let text = value.replace(/\r\n?/g, "\n").replace(INVISIBLE, "");
  if (!multiline) text = text.replace(/\n/g, " ");
  return text.replace(/[ \t]+/g, " ").replace(/\n{3,}/g, "\n\n").trim();
}

// "1.0" -> "1.0.0": the catalog keeps three numbers.
export function fullVersion(version: string): string {
  return version.split(".").length === 2 ? `${version}.0` : version;
}

export function isEmail(email: string): boolean {
  return email.length <= 254 && EMAIL.test(email);
}

// The catalog's key for a translation: from the game's title, Latin letters and digits only.
export function slugify(title: string): string {
  return title
    .replace(/[™®©℠]/g, "") // NFKD would spell ™ as "TM"
    .normalize("NFKD")
    .replace(/[\u0300-\u036f]/g, "")
    .toLowerCase()
    .replace(/&/g, " and ")
    .replace(/[^a-z0-9]+/g, "-")
    .replace(/^-+|-+$/g, "")
    .slice(0, 48)
    .replace(/-+$/, "");
}

function percent(value: unknown): number | null | undefined {
  if (value === null || value === undefined || value === "") return null;
  const n = typeof value === "number" ? value : Number(value);
  return Number.isInteger(n) && n >= 0 && n <= 100 ? n : undefined;
}

// Cleans what came in and lists what is wrong with it; `form` is only set when nothing is.
export function checkForm(raw: unknown): { form: SubmissionForm | null; errors: FieldError[] } {
  const errors: FieldError[] = [];
  const add = (field: string, message: string) => errors.push({ field, message });
  const body = (typeof raw === "object" && raw !== null ? raw : {}) as Record<string, unknown>;
  const m = (typeof body.meta === "object" && body.meta !== null ? body.meta : {}) as Record<string, unknown>;

  const meta: SubmissionMeta = {
    title: clean(m.title),
    version: clean(m.version),
    authors: clean(m.authors),
    authors_url: clean(m.authors_url) || null,
    description: clean(m.description, true),
    changelog: clean(m.changelog, true) || null,
    text_pct: null,
    textures_pct: null,
    voice: m.voice === true,
    hint: clean(m.hint) || null,
  };
  if (meta.title.length < 2 || meta.title.length > 80) add("title", "Назва гри: від 2 до 80 символів.");
  else if (slugify(meta.title).length < 2) add("title", "Вкажіть оригінальну назву гри латиницею, як на коробці.");
  if (!VERSION.test(meta.version)) add("version", "Версія у форматі 1.0 або 1.0.0.");
  else meta.version = fullVersion(meta.version);
  if (meta.authors.length < 2 || meta.authors.length > 120) add("authors", "Автори: від 2 до 120 символів.");
  if (meta.authors_url !== null && !isHttpsUrl(meta.authors_url)) add("authors_url", "Посилання має починатися з https:// і бути не довшим за 200 символів.");
  if (meta.description.length < 20 || meta.description.length > 2000) add("description", "Опис: від 20 до 2000 символів.");
  if (meta.changelog !== null && meta.changelog.length > 2000) add("changelog", "«Що нового»: до 2000 символів.");
  if (meta.hint !== null && hintProblem(meta.hint)) add("hint", `Підказка: ${hintProblem(meta.hint)}`);
  const text = percent(m.text_pct);
  const textures = percent(m.textures_pct);
  if (text === undefined) add("text_pct", "Відсоток тексту — ціле число від 0 до 100.");
  else meta.text_pct = text;
  if (textures === undefined) add("textures_pct", "Відсоток текстур — ціле число від 0 до 100.");
  else meta.textures_pct = textures;

  const email = clean(body.email).toLowerCase();
  if (!isEmail(email)) add("email", "Вкажіть справжню адресу пошти.");

  const format: SubmissionFormat = body.format === "vpk" ? "vpk" : "patch";
  const vpk = format === "vpk";
  const vpkUrl = vpk ? (typeof body.vpk_url === "string" ? body.vpk_url.trim() : "") : null;
  if (vpkUrl !== null) {
    const problem = vpkUrl === "" ? "Вкажіть пряме посилання на VPK." : linkProblem(vpkUrl);
    if (problem) add("vpk_url", problem);
  }

  const variants: SubmissionVariant[] = [];
  const rawVariants = vpk ? [] : Array.isArray(body.variants) ? body.variants : [];
  if (!vpk && (rawVariants.length === 0 || rawVariants.length > 8)) add("variants", "Потрібно від 1 до 8 видань гри.");
  const seen = new Set<string>();
  for (const v of rawVariants.slice(0, 8)) {
    const item = (typeof v === "object" && v !== null ? v : {}) as Record<string, unknown>;
    const tid = typeof item.tid === "string" ? item.tid : "";
    const appVer = typeof item.app_ver === "string" ? item.app_ver : "";
    const region = item.region as Region;
    if (!TID.test(tid)) add("variants", `${tid || "Title ID"}: має бути як PCSB00360.`);
    else if (!APP_VER.test(appVer)) add("variants", `${tid}: версія гри має бути як 01.01.`);
    else if (seen.has(`${tid} ${appVer}`)) add("variants", `${tid} ${appVer} вказано двічі.`);
    else if (!REGIONS.includes(region)) add("variants", `${tid}: виберіть регіон гри.`);
    else variants.push({ tid, app_ver: appVer, region });
    seen.add(`${tid} ${appVer}`);
  }

  const rawFiles = (typeof body.files === "object" && body.files !== null ? body.files : {}) as Record<string, unknown>;
  const files = { patch: null } as SubmissionForm["files"];
  for (const part of PARTS) {
    if (part === "patch" && vpk) continue;
    const f = (typeof rawFiles[part] === "object" && rawFiles[part] !== null ? rawFiles[part] : {}) as Record<string, unknown>;
    const size = f.size;
    const sha256 = f.sha256;
    if (typeof size !== "number" || !Number.isSafeInteger(size) || size <= 0 || size > PART_LIMITS[part]) {
      add(part, `${PART_LABELS[part]}: розмір до ${formatLimit(PART_LIMITS[part])}.`);
    } else if (typeof sha256 !== "string" || !SHA256.test(sha256)) {
      add(part, `${PART_LABELS[part]}: немає контрольної суми.`);
    } else {
      files[part] = { size, sha256 };
    }
  }

  const shots: DeclaredShot[] = [];
  const rawShots = Array.isArray(body.shots) ? body.shots : [];
  if (rawShots.length > MAX_SHOTS) add("shots", `Не більше ${MAX_SHOTS} скріншотів.`);
  rawShots.slice(0, MAX_SHOTS).forEach((s, i) => {
    const f = (typeof s === "object" && s !== null ? s : {}) as Record<string, unknown>;
    const caption = clean(f.caption);
    if (typeof f.size !== "number" || !Number.isSafeInteger(f.size) || f.size <= 0 || f.size > IMAGES.shot.maxBytes) {
      add("shots", `Скріншот ${i + 1}: розмір до ${formatLimit(IMAGES.shot.maxBytes)}.`);
    } else if (typeof f.sha256 !== "string" || !SHA256.test(f.sha256)) {
      add("shots", `Скріншот ${i + 1}: немає контрольної суми.`);
    } else if (captionProblem(caption)) {
      add("shots", `Скріншот ${i + 1}: ${captionProblem(caption)}`);
    } else {
      shots.push({ size: f.size, sha256: f.sha256, caption: caption || null });
    }
  });

  let web: DeclaredFile | null = null;
  if (body.web !== undefined && body.web !== null) {
    const f = (typeof body.web === "object" ? body.web : {}) as Record<string, unknown>;
    if (typeof f.size !== "number" || !Number.isSafeInteger(f.size) || f.size <= 0 || f.size > WEB_IMAGE.maxBytes) {
      add("web", `${WEB_IMAGE.label}: розмір до ${formatLimit(WEB_IMAGE.maxBytes)}.`);
    } else if (typeof f.sha256 !== "string" || !SHA256.test(f.sha256)) {
      add("web", `${WEB_IMAGE.label}: немає контрольної суми.`);
    } else {
      web = { size: f.size, sha256: f.sha256 };
    }
  }

  if (body.agree !== true) add("agree", "Підтвердьте, що маєте право публікувати переклад.");
  return { form: errors.length === 0 ? { meta, email, format, vpk_url: vpkUrl, variants, files, shots, web } : null, errors };
}

export const PART_LABELS: Record<Part, string> = { patch: "Пакет перекладу", icon: "Іконка", banner: "Банер" };

function isHttpsUrl(value: string): boolean {
  if (value.length > 200) return false;
  try {
    const url = new URL(value);
    return url.protocol === "https:" && url.hostname.includes(".") && !url.username && !url.password;
  } catch {
    return false;
  }
}

export function formatLimit(bytes: number): string {
  return bytes >= 1024 * 1024 ? `${bytes / 1024 / 1024} МБ` : `${bytes / 1024} КБ`;
}
