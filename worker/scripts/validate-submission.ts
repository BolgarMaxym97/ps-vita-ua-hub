// Run by .github/workflows/validate-submission.yml on one submission:
//   HUB_URL=https://psvita-ua-hub.<account>.workers.dev SUBMISSION_ID=<id> VERDICT_HMAC=... node validate-submission.mjs
// (bundled first: the workflow runs esbuild on this file). Locally, against `wrangler dev`, the same
// with HUB_URL=http://127.0.0.1:8787 and the VERDICT_HMAC from .dev.vars.
//
// Downloads the files (package, icon, banner, screenshots), checks every byte (src/validate/deep.ts),
// uploads each file of the package and the cleaned pictures, then sends the verdict. Nothing from
// the package is ever run.
// A VPK by link: the VPK comes from its author's server to a temporary file, hashed as it streams;
// its Title ID read from sce_sys/param.sfo (src/validate/vpk.ts); then the pictures as above.

import { createHash } from "node:crypto";
import { closeSync, mkdtempSync, openSync, readSync, rmSync, writeSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { EMPTY_SHA256, signRequest } from "../src/action-auth";
import { checkPictures, deepCheck, emptyResult, sha256, type DeepResult } from "../src/validate/deep";
import { readVpk, vpkIssues, type VpkInfo } from "../src/validate/vpk";

const hub = (process.env.HUB_URL ?? "").replace(/\/+$/, "");
const id = process.env.SUBMISSION_ID ?? "";
const secret = process.env.VERDICT_HMAC ?? "";
if (!/^https?:\/\/[^/]+$/.test(hub) || !/^[0-9a-f]{16}$/.test(id) || !secret) {
  console.error("HUB_URL, SUBMISSION_ID (16 hex) and VERDICT_HMAC are required");
  process.exit(2);
}
const base = `/v1/submissions/${id}`;

async function call(method: string, path: string, body?: Uint8Array | string, bodySha = EMPTY_SHA256): Promise<Response> {
  const headers: Record<string, string> = await signRequest(secret, method, path, bodySha);
  if (typeof body === "string") headers["Content-Type"] = "application/json";
  const response = await fetch(hub + path, { method, headers, body });
  if (!response.ok) throw new Error(`${method} ${path}: ${response.status} ${await response.text()}`);
  return response;
}

async function download(part: string, expected: { size: number; sha256: string }): Promise<Uint8Array> {
  const bytes = new Uint8Array(await (await call("GET", `${base}/action/${part}`)).arrayBuffer());
  if (bytes.byteLength !== expected.size || (await sha256(bytes)) !== expected.sha256) throw new Error(`${part}: bytes differ from the form`);
  return bytes;
}

// `name` is an R2 key's end: package entries keep their spaces and dots, so each segment is encoded.
async function upload(name: string, bytes: Uint8Array): Promise<void> {
  await call("PUT", `${base}/action/out/${name.split("/").map(encodeURIComponent).join("/")}`, bytes, await sha256(bytes));
}

async function verdict(body: object): Promise<string> {
  const text = JSON.stringify(body);
  const response = await call("POST", `${base}/verdict`, text, await sha256(new TextEncoder().encode(text)));
  return ((await response.json()) as { status: string }).status;
}

// The VPK at `url`, streamed to a temporary file: its size and sha256, then what it is. A server that
// sends more than the Worker found when the form came in is cut off there.
async function fetchVpk(url: string, expected: number): Promise<{ size: number; sha256: string; info: VpkInfo } | string> {
  let response: Response;
  try {
    response = await fetch(url, { redirect: "follow", headers: { "User-Agent": "psvita-ua-hub-check" } });
  } catch {
    return "сервер за посиланням не відповів";
  }
  if (!response.ok || !response.body) return `сервер відповів кодом ${response.status}`;
  const dir = mkdtempSync(join(tmpdir(), "vpk-"));
  const path = join(dir, "app.vpk");
  const fd = openSync(path, "w+");
  try {
    const hash = createHash("sha256");
    let size = 0;
    for await (const chunk of response.body as unknown as AsyncIterable<Uint8Array>) {
      size += chunk.byteLength;
      if (size > expected) return `за посиланням більше ${expected} байт, ніж було під час заявки`;
      hash.update(chunk);
      writeSync(fd, chunk);
    }
    if (size !== expected) return `за посиланням ${size} байт, а під час заявки було ${expected}`;
    const readAt = (offset: number, length: number) => {
      const buffer = new Uint8Array(length);
      const n = readSync(fd, buffer, 0, length, offset);
      return buffer.subarray(0, n);
    };
    const info = readVpk(readAt, size);
    return typeof info === "string" ? info : { size, sha256: hash.digest("hex"), info };
  } finally {
    closeSync(fd);
    rmSync(dir, { recursive: true, force: true });
  }
}

async function checkVpk(
  url: string,
  expected: number,
  icon: Uint8Array,
  banner: Uint8Array,
  shots: Uint8Array[],
  web: Uint8Array | null,
): Promise<{ result: DeepResult; vpk: { tid: string; title: string; size: number; sha256: string } | null }> {
  const result = emptyResult();
  const vpk = await fetchVpk(url, expected);
  if (typeof vpk === "string") {
    result.issues.push({ level: "error", code: "BAD_VPK", message: `VPK: ${vpk}.` });
  } else {
    result.issues.push(...vpkIssues(vpk.info));
    result.stats.entries = vpk.info.entries;
    result.stats.unpacked = vpk.info.unpacked;
    result.tree = `${vpk.info.tid} «${vpk.info.title}» v${vpk.info.appVer}: ${vpk.info.entries} файлів`;
    console.log(`VPK ${vpk.info.tid} "${vpk.info.title}" ${vpk.info.appVer}, ${vpk.size} B, sha256 ${vpk.sha256}`);
  }
  await checkPictures(result, icon, banner, shots, web);
  result.ok = !result.issues.some((i) => i.level === "error");
  return { result, vpk: typeof vpk === "string" ? null : { tid: vpk.info.tid, title: vpk.info.title, size: vpk.size, sha256: vpk.sha256 } };
}

async function main(): Promise<void> {
  const info = (await (await call("GET", `${base}/action`)).json()) as {
    format: "patch" | "vpk";
    vpk: { url: string; size: number } | null;
    variants: { tid: string; app_ver: string }[];
    files: Record<"patch" | "icon" | "banner", { size: number; sha256: string }>;
    shots: { size: number; sha256: string }[];
    web: { size: number; sha256: string } | null;
  };
  if (info.format === "vpk" && !info.vpk) throw new Error("a VPK submission without its link");
  const web = info.web ? await download("web", info.web) : null;
  const [icon, banner, ...shots] = await Promise.all([
    download("icon", info.files.icon),
    download("banner", info.files.banner),
    ...info.shots.map((s, i) => download(`shot${i + 1}`, s)),
  ]);

  let result: DeepResult;
  let vpk: { tid: string; title: string; size: number; sha256: string } | null = null;
  if (info.vpk) {
    ({ result, vpk } = await checkVpk(info.vpk.url, info.vpk.size, icon, banner, shots, web));
  } else {
    result = await deepCheck(await download("patch", info.files.patch), info.variants, icon, banner, shots, web);
  }
  for (const issue of result.issues) console.log(`${issue.level} ${issue.code}: ${issue.message}`);

  if (result.ok) {
    for (const f of result.files) await upload(`f/${f.name}`, f.bytes);
    await upload("icon.png", result.icon!.bytes);
    await upload("banner.jpg", result.banner!.bytes);
    for (const [i, shot] of result.shots.entries()) await upload(`shot${i + 1}.jpg`, shot.bytes);
    if (result.web) await upload(`web.${result.web.type}`, result.web.bytes);
    if (!info.vpk) await upload("filelist.txt", new TextEncoder().encode(result.filelist));
  }
  const status = await verdict({
    ok: result.ok,
    issues: result.issues,
    stats: result.stats,
    tree: result.tree,
    manifest: result.manifest,
    vpk,
    icon: result.icon && { size: result.icon.size, sha256: result.icon.sha256 },
    banner: result.banner && { size: result.banner.size, sha256: result.banner.sha256 },
    shots: result.shots.map(({ size, sha256 }) => ({ size, sha256 })),
    web: result.web && { size: result.web.size, sha256: result.web.sha256, type: result.web.type },
  });
  console.log(`${id}: ${status}`);
  console.log(result.tree);
}

main().catch(async (e: unknown) => {
  console.error(e);
  // The author learns it failed now, not when the Cron gives up in half an hour.
  try {
    await verdict({
      ok: false,
      issues: [{ level: "error", code: "CHECK_CRASHED", message: "Автоматична перевірка зламалася на цьому пакеті. Напишіть мені — розберемось." }],
      stats: {},
      tree: "",
      manifest: null,
      vpk: null,
      icon: null,
      banner: null,
      shots: [],
      web: null,
    });
  } catch {
    /* the Cron marks it failed later */
  }
  process.exit(1);
});
