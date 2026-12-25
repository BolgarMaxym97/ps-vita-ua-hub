import { createExecutionContext, SELF, waitOnExecutionContext } from "cloudflare:test";
import { env } from "cloudflare:workers";
import { beforeEach, describe, expect, it } from "vitest";
import { EMPTY_SHA256, signRequest } from "../src/action-auth";
import { outKey } from "../src/action";
import type { Outbound } from "../src/outbound";
import { handleOwners } from "../src/owner";
import { handleSubmissions, incomingKey, sweep } from "../src/submissions";
import { handleTelegram } from "../src/telegram";
import { checkPictures, deepCheck, emptyResult, sha256, type DeepResult } from "../src/validate/deep";
import { BANNER, ICON, makePackage, sha, SHOT, text, WEB, type FixtureVariant } from "./fixtures";

const BASE = "https://hub.example";
const EU: FixtureVariant = { tid: "PCSB00360", app_ver: "01.01", region: "EU" };
const US: FixtureVariant = { tid: "PCSE00120", app_ver: "01.01", region: "US" };

const mails: string[] = [];
let tgDown: string | null = null; // the chat Telegram refuses to write to
const chatOf = (body: Record<string, unknown> | FormData) => String(body instanceof FormData ? body.get("chat_id") : body.chat_id);
const tg: { method: string; body: Record<string, unknown> | FormData }[] = [];
const out: Outbound = {
  // a VPK link: a file of 4096 bytes
  link: async () => new Response(new Uint8Array(1), { status: 206, headers: { "Content-Range": "bytes 0-0/4096", "Content-Type": "application/octet-stream" } }),
  verifyTurnstile: async () => true,
  sendEmail: async (_to, subject) => void mails.push(subject),
  dispatchValidation: async () => "ok",
  telegram: async (method, body) => {
    tg.push({ method, body });
    if (tgDown !== null && chatOf(body) === tgDown) return null;
    return { message_id: 1 };
  },
};

async function call(path: string, init: RequestInit = {}) {
  const ctx = createExecutionContext();
  const headers = new Headers(init.headers);
  headers.set("CF-Connecting-IP", `10.1.${Math.floor(Math.random() * 250)}.${Math.floor(Math.random() * 250)}`);
  const response = await handleSubmissions(new Request(BASE + path, { ...init, headers }), env, ctx, out);
  await waitOnExecutionContext(ctx);
  return response!;
}

async function signed(method: string, path: string, body?: Uint8Array | string, time?: number) {
  const data = typeof body === "string" ? text(body) : body;
  const headers = await signRequest("test-hmac", method, path, data ? await sha256(data) : EMPTY_SHA256, time);
  if (data) headers["Content-Length"] = String(data.byteLength);
  return call(path, { method, headers, body: data });
}

interface Options {
  extra?: Record<string, unknown>;
  version?: string;
  variants?: FixtureVariant[];
  shots?: { bytes: Uint8Array; caption: string | null }[];
  web?: Uint8Array | null;
  vpk?: boolean;
}

// A submission as finalize leaves it: files in R2, waiting for the Action.
async function validating(o: Options = {}): Promise<{ id: string; pkg: Uint8Array | null; variants: FixtureVariant[] }> {
  const variants = o.variants ?? [EU];
  const pkg = o.vpk ? null : await makePackage(variants);
  const files: Record<string, Uint8Array> = { ...(pkg ? { patch: pkg } : {}), icon: ICON, banner: BANNER };
  const shots = o.shots ?? [];
  const form = {
    turnstile: "t",
    agree: true,
    email: "author@example.com",
    format: o.vpk ? "vpk" : "patch",
    vpk_url: o.vpk ? "https://example.com/app.vpk" : null,
    meta: { title: `Game ${Math.random().toString(36).slice(2, 8)}`, version: o.version ?? "1.0.0", authors: "Хтось", description: "Перекладено всю гру повністю.", voice: true, hint: "У налаштуваннях гри вибери English" },
    variants: o.vpk ? [] : variants,
    files: Object.fromEntries(await Promise.all(Object.entries(files).map(async ([k, v]) => [k, { size: v.byteLength, sha256: await sha(v) }]))),
    shots: await Promise.all(shots.map(async (s) => ({ size: s.bytes.byteLength, sha256: await sha(s.bytes), caption: s.caption }))),
    web: o.web ? { size: o.web.byteLength, sha256: await sha(o.web) } : null,
    ...o.extra,
  };
  if (o.web) files.web = o.web;
  shots.forEach((s, i) => (files[`shot${i + 1}`] = s.bytes));
  const response = await call("/v1/submissions", { method: "POST", body: JSON.stringify(form) });
  const created = (await response.json()) as { id: string; token: string; error?: string };
  if (response.status !== 201) throw new Error(created.error);
  for (const [part, data] of Object.entries(files)) {
    const put = await call(`/v1/submissions/${created.id}/${part}`, { method: "PUT", body: data, headers: { Authorization: `Bearer ${created.token}`, "Content-Length": String(data.byteLength) } });
    expect(put.status).toBe(204);
  }
  const done = await call(`/v1/submissions/${created.id}/finalize`, { method: "POST", headers: { Authorization: `Bearer ${created.token}` } });
  if (done.status !== 200) throw new Error(JSON.stringify(await done.json()));
  return { id: created.id, pkg, variants };
}

// What scripts/validate-submission.ts does after its check: the outputs, then the verdict.
async function sendOutputs(id: string, result: DeepResult) {
  for (const f of result.files) {
    const name = `f/${f.name}`.split("/").map(encodeURIComponent).join("/");
    expect((await signed("PUT", `/v1/submissions/${id}/action/out/${name}`, f.bytes)).status).toBe(204);
  }
  await signed("PUT", `/v1/submissions/${id}/action/out/icon.png`, result.icon!.bytes);
  await signed("PUT", `/v1/submissions/${id}/action/out/banner.jpg`, result.banner!.bytes);
  for (const [i, s] of result.shots.entries()) await signed("PUT", `/v1/submissions/${id}/action/out/shot${i + 1}.jpg`, s.bytes);
  if (result.web) await signed("PUT", `/v1/submissions/${id}/action/out/web.${result.web.type}`, result.web.bytes);
  if (result.filelist) await signed("PUT", `/v1/submissions/${id}/action/out/filelist.txt`, text(result.filelist));
}

function verdictOf(result: DeepResult, vpk: object | null = null, issues = result.issues) {
  return JSON.stringify({
    ok: result.ok,
    issues,
    stats: result.stats,
    tree: result.tree,
    manifest: result.manifest,
    vpk,
    icon: result.icon && { size: result.icon.size, sha256: result.icon.sha256 },
    banner: result.banner && { size: result.banner.size, sha256: result.banner.sha256 },
    shots: result.shots.map(({ size, sha256 }) => ({ size, sha256 })),
    web: result.web && { size: result.web.size, sha256: result.web.sha256, type: result.web.type },
  });
}

async function reviewed(o: Options = {}): Promise<string> {
  const { id, pkg, variants } = await validating(o);
  const shots = (o.shots ?? []).map((s) => s.bytes);
  let result: DeepResult;
  let vpk: object | null = null;
  if (pkg) {
    result = await deepCheck(pkg, variants, ICON, BANNER, shots, o.web ?? null);
  } else {
    result = emptyResult();
    await checkPictures(result, ICON, BANNER, shots, o.web ?? null);
    result.ok = true;
    vpk = { tid: "VITA00042", title: "Тест", size: 4096, sha256: "d".repeat(64) };
  }
  expect(result.ok).toBe(true);
  await sendOutputs(id, result);
  const issues = [...result.issues, { level: "warning" as const, code: "SENSITIVE_PATH", message: "<b>eboot.bin</b> змінено" }];
  expect((await signed("POST", `/v1/submissions/${id}/verdict`, verdictOf(result, vpk, issues))).status).toBe(200);
  return id;
}

async function tap(data: string, from = 4242, secret = "test-webhook") {
  const update = { callback_query: { id: "q1", from: { id: from }, data, message: { message_id: 7, chat: { id: 4242 } } } };
  const request = new Request(`${BASE}/v1/tg/webhook`, { method: "POST", body: JSON.stringify(update), headers: { "X-Telegram-Bot-Api-Secret-Token": secret } });
  return (await handleTelegram(request, env, out))!;
}

// The owner confirms their email with the code from the letter; the update may then go.
async function asOwner(slug: string, email = "author@example.com") {
  const post = (path: string, body: unknown) =>
    handleOwners(new Request(BASE + path, { method: "POST", body: JSON.stringify(body), headers: { "CF-Connecting-IP": `10.9.${Math.floor(Math.random() * 250)}.${Math.floor(Math.random() * 250)}` } }), env, out);
  expect((await post("/v1/owners/code", { slug, email }))?.status).toBe(204);
  const code = /Код (\d{6})/.exec(mails.at(-1) ?? "")![1];
  expect((await post("/v1/owners/verify", { slug, email, code }))?.status).toBe(204);
  return { kind: "update", slug };
}

async function status(id: string) {
  return env.DB.prepare("SELECT status, report_json, email FROM submissions WHERE id = ?").bind(id).first<{ status: string; report_json: string; email: string | null }>();
}

async function slugOf(id: string): Promise<string> {
  return (await env.DB.prepare("SELECT slug FROM submissions WHERE id = ?").bind(id).first<{ slug: string }>())!.slug;
}

beforeEach(async () => {
  mails.length = 0;
  tg.length = 0;
  tgDown = null;
  await env.DB.batch([
    env.DB.prepare("DELETE FROM submissions"),
    env.DB.prepare("DELETE FROM owner_codes"),
    env.DB.prepare("DELETE FROM owner_code_sends"),
    env.DB.prepare("DELETE FROM variant_files"),
    env.DB.prepare("DELETE FROM variants"),
    env.DB.prepare("DELETE FROM screenshots"),
    env.DB.prepare("DELETE FROM translations"),
    env.DB.prepare("INSERT OR REPLACE INTO storage_usage (id, bytes, measured_at) VALUES (1, 0, '2026-12-09T00:00:00Z')"),
  ]);
});

describe("action routes", () => {
  it("refuses unsigned, wrongly signed and old requests", async () => {
    const { id } = await validating();
    expect((await call(`/v1/submissions/${id}/action`)).status).toBe(401);
    const forged = await signRequest("wrong", "GET", `/v1/submissions/${id}/action`, EMPTY_SHA256);
    expect((await call(`/v1/submissions/${id}/action`, { headers: forged })).status).toBe(401);
    expect((await signed("GET", `/v1/submissions/${id}/action`, undefined, Math.floor(Date.now() / 1000) - 600)).status).toBe(401);
  });

  it("hands out the files and takes the verdict", async () => {
    const { id, pkg } = await validating();
    const info = (await (await signed("GET", `/v1/submissions/${id}/action`)).json()) as { format: string; variants: unknown; files: { patch: { sha256: string } } };
    expect(info.format).toBe("patch");
    expect(info.variants).toEqual([EU]);
    expect(info.files.patch.sha256).toBe(await sha(pkg!));
    expect(new Uint8Array(await (await signed("GET", `/v1/submissions/${id}/action/patch`)).arrayBuffer())).toEqual(pkg);

    const result = await deepCheck(pkg!, [EU], ICON, BANNER);
    await sendOutputs(id, result);
    expect((await signed("POST", `/v1/submissions/${id}/verdict`, verdictOf(result))).status).toBe(200);
    const row = await status(id);
    expect(row?.status).toBe("review");
    expect(JSON.parse(row!.report_json).outputs.manifest.variants[0].tid).toBe("PCSB00360");
    expect(await env.FILES.head(outKey(id, "f/PCSB00360-0101/text/lang.txt.vcdiff"))).not.toBeNull();
  });

  it("takes only the outputs the Action makes, by their names", async () => {
    const { id } = await validating();
    for (const name of ["f/PCSB00360-0101/..%2Fx", "f/PCSB00360-0101/a%2F..%2F..%2Fx", "f/PCSB00360-0101/.hidden", "shot1.png", "PCSB00360.zip", "f/x/y"]) {
      expect((await signed("PUT", `/v1/submissions/${id}/action/out/${name}`, text("x"))).status).toBe(404);
    }
    expect((await signed("PUT", `/v1/submissions/${id}/action/out/f/PCSB00360-0101/a%20b.txt`, text("x"))).status).toBe(204);
    expect(await env.FILES.head(outKey(id, "f/PCSB00360-0101/a b.txt"))).not.toBeNull();
  });

  it("will not pass a verdict whose files never arrived", async () => {
    const { id, pkg } = await validating();
    const result = await deepCheck(pkg!, [EU], ICON, BANNER);
    await signed("PUT", `/v1/submissions/${id}/action/out/icon.png`, result.icon!.bytes);
    await signed("PUT", `/v1/submissions/${id}/action/out/banner.jpg`, result.banner!.bytes);
    expect((await signed("POST", `/v1/submissions/${id}/verdict`, verdictOf(result))).status).toBe(409);
    expect((await status(id))?.status).toBe("validating");
  });

  it("refuses a verdict for other games than the form names", async () => {
    const { id } = await validating();
    const other = await makePackage([US]);
    const result = await deepCheck(other, [US], ICON, BANNER);
    await sendOutputs(id, result);
    expect((await signed("POST", `/v1/submissions/${id}/verdict`, verdictOf(result))).status).toBe(409);
  });

  it("fails the submission, removes its files and writes to the author", async () => {
    const { id } = await validating();
    await signed("PUT", `/v1/submissions/${id}/action/out/filelist.txt`, text("x"));
    const verdict = JSON.stringify({ ok: false, issues: [{ level: "error", code: "BAD_DELTA", message: "дельту стиснуто LZMA" }], stats: {}, tree: "", manifest: null, vpk: null, icon: null, banner: null, shots: [], web: null });
    expect((await signed("POST", `/v1/submissions/${id}/verdict`, verdict)).status).toBe(200);
    expect(await status(id)).toMatchObject({ status: "failed", email: null });
    expect(await env.FILES.head(incomingKey(id, "patch"))).toBeNull();
    expect(await env.FILES.head(outKey(id, "filelist.txt"))).toBeNull();
    expect(mails.at(-1)).toContain("не пройшла перевірку");
    const notice = tg.find((m) => m.method === "sendMessage" && String((m.body as { text?: string }).text).includes(`#${id}`));
    expect((notice?.body as { text: string }).text).toMatch(/Не пройшла перевірку.*\nдельту стиснуто LZMA/s);
  });

  it("accepts nothing once the submission left validating", async () => {
    const { id } = await validating();
    await env.DB.prepare("UPDATE submissions SET status = 'review' WHERE id = ?").bind(id).run();
    expect((await signed("GET", `/v1/submissions/${id}/action/patch`)).status).toBe(409);
  });
});

describe("moderation", () => {
  it("sends the moderator the pictures, the summary with buttons, the file tree and list", async () => {
    const id = await reviewed();
    expect(tg.map((c) => c.method)).toEqual(["sendMediaGroup", "sendMessage", "sendMessage", "sendDocument"]);
    const text = (tg[1].body as { text: string }).text;
    expect(text).toContain(`#${id}`);
    expect(text).toContain("EU <code>PCSB00360</code> · версія гри 01.01");
    expect(text).toContain("🎙 озвучення");
    expect(text).toContain("Підказка після встановлення: У налаштуваннях гри вибери English");
    expect(text).toContain("&lt;b&gt;eboot.bin&lt;/b&gt;"); // the checker's text never becomes markup
    expect(text).toMatch(/\/v1\/mod\/[0-9a-f]{16}\/package\.zip\?e=\d+&s=[0-9a-f]{64}/);
    expect(JSON.stringify((tg[1].body as { reply_markup: unknown }).reply_markup)).toContain(`pub:${id}`);
    expect((tg[2].body as { text: string }).text).toContain("Δ text/lang.txt");
  });

  it("serves the package only by an unexpired, signed link", async () => {
    await reviewed();
    const link = new URL(/href="([^"]+)"/.exec((tg[1].body as { text: string }).text)![1].replace(/&amp;/g, "&"));
    const ok = await handleTelegram(new Request(BASE + link.pathname + link.search), env, out);
    expect(ok?.status).toBe(200);
    expect(ok?.headers.get("Content-Type")).toBe("application/zip");
    const forged = await handleTelegram(new Request(`${BASE}${link.pathname}?e=${link.searchParams.get("e")}&s=${"0".repeat(64)}`), env, out);
    expect(forged?.status).toBe(403);
  });

  it("ignores taps from anyone but the moderator and requests without the secret", async () => {
    const id = await reviewed();
    expect((await tap(`pub:${id}`, 1)).status).toBe(200);
    expect((await tap(`pub:${id}`, 4242, "wrong")).status).toBe(401);
    expect((await status(id))?.status).toBe("review");
  });

  it("publishes every game build and its files into the catalog with one tap", async () => {
    const id = await reviewed({ variants: [EU, US] });
    expect((await tap(`pub:${id}`)).status).toBe(200);
    expect((await status(id))?.status).toBe("published");
    const slug = await slugOf(id);

    const t = await env.DB.prepare("SELECT published, version, voice, hint, owner_email, kind FROM translations WHERE slug = ?").bind(slug).first();
    expect(t).toMatchObject({ published: 1, version: "1.0.0", voice: 1, hint: "У налаштуваннях гри вибери English", owner_email: "author@example.com", kind: "patch" });
    const key = `${slug}/1.0.0/PCSB00360-0101/text/lang.txt.vcdiff`;
    expect(await env.FILES.head(key)).not.toBeNull();
    expect(await env.FILES.head(`${slug}/banner.jpg`)).not.toBeNull();
    expect(await env.FILES.head(outKey(id, "icon.png"))).toBeNull(); // incoming/ cleaned
    expect(mails.at(-1)).toContain("опубліковано");

    const catalog = (await (await SELF.fetch(`${BASE}/v1/catalog`)).json()) as { items: { slug: string; voice: boolean; variants: { tid: string; region: string; files: { path: string; kind: string; key: string; source?: string }[] }[] }[] };
    const item = catalog.items.find((i) => i.slug === slug)!;
    expect(item.voice).toBe(true);
    expect(item.variants.map((v) => [v.tid, v.region])).toEqual([["PCSB00360", "EU"], ["PCSE00120", "US"]]);
    expect(item.variants[0].files).toEqual([
      expect.objectContaining({ path: "text/extra.txt", kind: "new", key: `${slug}/1.0.0/PCSB00360-0101/text/extra.txt` }),
      expect.objectContaining({ path: "text/lang.txt", kind: "delta", source: "app", key }),
    ]);
    // the console downloads it through /v1/f/
    expect((await SELF.fetch(`${BASE}/v1/f/${key}`)).status).toBe(200);

    tg.length = 0;
    await tap(`pub:${id}`); // a second tap changes nothing
    expect(tg.at(-1)).toMatchObject({ method: "answerCallbackQuery" });
  });

  it("asks for a reason, then rejects", async () => {
    const id = await reviewed();
    await tap(`rej:${id}`);
    expect(JSON.stringify(tg.find((c) => c.method === "editMessageReplyMarkup")?.body)).toContain(`rej:${id}:piracy`);
    expect((await status(id))?.status).toBe("review");

    await tap(`rej:${id}:piracy`);
    const row = await env.DB.prepare("SELECT status, reject_reason FROM submissions WHERE id = ?").bind(id).first<{ status: string; reject_reason: string }>();
    expect(row?.status).toBe("rejected");
    expect(row?.reject_reason).toContain("файли гри");
    expect(await env.FILES.head(incomingKey(id, "patch"))).toBeNull();
    expect(mails.at(-1)).toContain("відхилено");
  });
});

describe("updates by the owner's email", () => {
  async function published() {
    const id = await reviewed();
    await tap(`pub:${id}`);
    return slugOf(id);
  }

  it("refuses an update without a confirmed code, or from another email", async () => {
    const slug = await published();
    await expect(validating({ extra: { kind: "update", slug }, version: "1.1.0" })).rejects.toThrow("OWNER_NOT_CONFIRMED");
    await asOwner(slug);
    await expect(validating({ extra: { kind: "update", slug, email: "someone@example.com" }, version: "1.1.0" })).rejects.toThrow("OWNER_NOT_CONFIRMED");
    await expect(validating({ extra: { kind: "update", slug: "no-such-game" }, version: "1.1.0" })).rejects.toThrow("NO_TRANSLATION");
  });

  it("refuses the version already in the catalog and keeps the code for the next try", async () => {
    const slug = await published();
    await asOwner(slug);
    await expect(validating({ extra: { kind: "update", slug }, version: "1.0.0" })).rejects.toThrow("SAME_VERSION");
    await validating({ extra: { kind: "update", slug }, version: "1.1.0" });
  });

  it("refuses translations added by hand: they have no owner", async () => {
    const slug = await published();
    await env.DB.prepare("UPDATE translations SET owner_email = NULL WHERE slug = ?").bind(slug).run();
    await expect(validating({ extra: { kind: "update", slug }, version: "1.1.0" })).rejects.toThrow("NO_OWNER");
  });

  it("replaces the game builds and their files, and removes the old version's files", async () => {
    const slug = await published();
    tg.length = 0;
    const id = await reviewed({ extra: await asOwner(slug), version: "1.1.0", variants: [US] });
    expect((tg.find((c) => c.method === "sendMessage")?.body as { text: string }).text).toContain("🔄 Оновлення");
    await tap(`pub:${id}`);

    expect((await status(id))?.status).toBe("published");
    const variants = (await env.DB.prepare("SELECT title_id, region FROM variants WHERE slug = ?").bind(slug).all()).results;
    expect(variants).toEqual([{ title_id: "PCSE00120", region: "US" }]);
    const keys = (await env.DB.prepare("SELECT key FROM variant_files").all<{ key: string }>()).results.map((r) => r.key).sort();
    expect(keys).toEqual([`${slug}/1.1.0/PCSE00120-0101/text/extra.txt`, `${slug}/1.1.0/PCSE00120-0101/text/lang.txt.vcdiff`]);
    expect(await env.FILES.head(`${slug}/1.1.0/PCSE00120-0101/text/lang.txt.vcdiff`)).not.toBeNull();
    expect(await env.FILES.head(`${slug}/1.0.0/PCSB00360-0101/text/lang.txt.vcdiff`)).toBeNull();
    expect(mails.at(-1)).toContain("оновлено");
  });

  it("will not publish an update once the translation has another owner", async () => {
    const slug = await published();
    const id = await reviewed({ extra: await asOwner(slug), version: "1.1.0" });
    await env.DB.prepare("UPDATE translations SET owner_email = ? WHERE slug = ?").bind("someone@example.com", slug).run();
    await tap(`pub:${id}`);
    expect((await status(id))?.status).toBe("review");
  });
});

describe("screenshots and the website's picture", () => {
  it("publishes the screenshots with their captions and the box art", async () => {
    const id = await reviewed({ shots: [{ bytes: SHOT, caption: "Головне меню: «НОВА ГРА»" }, { bytes: SHOT, caption: null }], web: WEB });
    const media = JSON.parse((tg.find((c) => c.method === "sendMediaGroup")!.body as FormData).get("media") as string) as { media: string; caption?: string }[];
    expect(media.map((m) => m.media)).toEqual(["attach://web", "attach://banner", "attach://icon", "attach://shot1", "attach://shot2"]);
    expect(media[3].caption).toBe("Скріншот 1: Головне меню: «НОВА ГРА»");

    await tap(`pub:${id}`);
    const slug = await slugOf(id);
    const rows = (await env.DB.prepare("SELECT position, caption FROM screenshots WHERE slug = ? ORDER BY position").bind(slug).all()).results;
    expect(rows).toEqual([{ position: 1, caption: "Головне меню: «НОВА ГРА»" }, { position: 2, caption: null }]);
    expect(await env.FILES.head(`${slug}/shots/2.jpg`)).not.toBeNull();
    const catalog = (await (await SELF.fetch(`${BASE}/v1/catalog`)).json()) as { items: { slug: string; web_image: { key: string } | null; screenshots: { key: string }[] }[] };
    const item = catalog.items.find((i) => i.slug === slug)!;
    expect(item.web_image?.key).toBe(`${slug}/web.jpg`);
    expect(item.screenshots.map((s) => s.key)).toEqual([`${slug}/shots/1.jpg`, `${slug}/shots/2.jpg`]);
  });

  it("fails the quick check on a screenshot of the wrong size", async () => {
    await expect(validating({ shots: [{ bytes: BANNER, caption: null }] })).rejects.toThrow("IMAGE_SIZE");
  });
});

describe("a homebrew VPK by link", () => {
  it("goes through the check without a package and publishes the link", async () => {
    const { id } = await validating({ vpk: true });
    const info = (await (await signed("GET", `/v1/submissions/${id}/action`)).json()) as { format: string; vpk: { url: string; size: number }; files: Record<string, unknown> };
    expect(info).toMatchObject({ format: "vpk", vpk: { url: "https://example.com/app.vpk", size: 4096 } });
    expect(Object.keys(info.files)).toEqual(["icon", "banner"]);

    await env.DB.prepare("DELETE FROM submissions WHERE id = ?").bind(id).run();
    const published = await reviewed({ vpk: true });
    expect((tg[1].body as { text: string }).text).toContain("📦 VPK");
    expect((tg[1].body as { text: string }).text).toContain("Title ID <code>VITA00042</code>");
    await tap(`pub:${published}`);
    const slug = await slugOf(published);
    const t = await env.DB.prepare("SELECT kind, vpk_url, vpk_size, vpk_title_id, vpk_sha256 FROM translations WHERE slug = ?").bind(slug).first();
    expect(t).toEqual({ kind: "vpk", vpk_url: "https://example.com/app.vpk", vpk_size: 4096, vpk_title_id: "VITA00042", vpk_sha256: "d".repeat(64) });
    expect((await env.DB.prepare("SELECT COUNT(*) AS n FROM variants WHERE slug = ?").bind(slug).first<{ n: number }>())!.n).toBe(0);
  });
});

describe("the backup moderator", () => {
  const BACKUP = 5353;
  const sentTo = (chat: number) => tg.filter((c) => chatOf(c.body) === String(chat));
  const textsTo = (chat: number) => sentTo(chat).map((c) => String((c.body as { text?: string }).text ?? "")).join("\n");
  const hoursAgo = (h: number) => new Date(Date.now() - h * 3600_000).toISOString().replace(/\.\d{3}Z$/, "Z");

  // A submission the moderator got `hours` ago, after one run of the Cron.
  async function waited(hours: number, worker: Env = env): Promise<string> {
    const id = await reviewed();
    await env.DB.prepare("UPDATE submissions SET notified_at = ? WHERE id = ?").bind(hoursAgo(hours), id).run();
    tg.length = 0;
    await sweep(worker, out);
    return id;
  }

  it("leaves a submission younger than a day to the moderator", async () => {
    await waited(23);
    expect(tg).toEqual([]);
  });

  it("gets a day-old one once, with everything but the author's email, and the moderator is told", async () => {
    const id = await waited(25);
    expect(sentTo(BACKUP).map((c) => c.method)).toEqual(["sendMediaGroup", "sendMessage", "sendMessage", "sendDocument"]);
    expect(JSON.stringify(sentTo(BACKUP)[1].body)).toContain(`pub:${id}`);
    expect(JSON.stringify(sentTo(BACKUP).map((c) => c.body))).not.toContain("author@example.com");
    expect(textsTo(4242)).toContain(`#${id} чекає понад 24 год`);

    tg.length = 0;
    await sweep(env, out);
    expect(tg).toEqual([]);
    expect(await status(id)).toMatchObject({ status: "review", email: "author@example.com" });
  });

  it("is tried again when Telegram did not deliver", async () => {
    tgDown = String(BACKUP);
    const id = await waited(25);
    expect(textsTo(4242)).toBe("");
    await tap(`pub:${id}`, BACKUP); // not handed over yet
    expect((await status(id))?.status).toBe("review");

    tgDown = null;
    tg.length = 0;
    await sweep(env, out);
    expect(textsTo(BACKUP)).toContain(id);
  });

  it("is off without BACKUP_TG_ID, or when it is the moderator's own", async () => {
    await waited(25, { ...env, BACKUP_TG_ID: undefined });
    expect(tg).toEqual([]);
    await sweep({ ...env, BACKUP_TG_ID: "4242" }, out);
    expect(tg).toEqual([]);
  });

  it("cannot decide what was not handed over", async () => {
    const id = await reviewed();
    for (const data of [`pub:${id}`, `rej:${id}`, `rej:${id}:other`]) await tap(data, BACKUP);
    expect((await status(id))?.status).toBe("review");
    expect(tg.some((c) => c.method === "editMessageReplyMarkup")).toBe(false);
  });

  it("publishes; the moderator is told, and their old buttons go on a tap", async () => {
    const id = await waited(25);
    tg.length = 0;
    await tap(`pub:${id}`, BACKUP);
    expect((await status(id))?.status).toBe("published");
    expect(textsTo(4242)).toMatch(new RegExp(`#${id} ✅ Опубліковано.*резервний модератор`, "s"));

    tg.length = 0;
    await tap(`rej:${id}`);
    expect(tg.map((c) => c.method)).toEqual(["editMessageReplyMarkup", "answerCallbackQuery"]);
    expect(tg[0].body).toMatchObject({ reply_markup: { inline_keyboard: [] } });
    expect((await status(id))?.status).toBe("published");
  });

  it("rejects with a reason", async () => {
    const id = await waited(25);
    await tap(`rej:${id}`, BACKUP);
    await tap(`rej:${id}:broken`, BACKUP);
    expect((await status(id))?.status).toBe("rejected");
  });

  it("hears of the moderator's decision only on what was handed over", async () => {
    const handed = await waited(25);
    tg.length = 0;
    await tap(`rej:${handed}:other`);
    expect(textsTo(BACKUP)).toMatch(/Відхилено.*основний модератор/s);

    const own = await reviewed();
    tg.length = 0;
    await tap(`rej:${own}:other`);
    expect(sentTo(BACKUP)).toEqual([]);
  });
});
