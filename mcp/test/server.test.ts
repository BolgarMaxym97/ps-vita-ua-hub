import { createServer as createHttpServer } from "node:http";
import type { AddressInfo } from "node:net";
import { mkdir, mkdtemp, readdir, readFile, rm, stat, symlink, truncate, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { Client, InMemoryTransport } from "@modelcontextprotocol/client";
import { StdioClientTransport } from "@modelcontextprotocol/client/stdio";
import { unzipSync } from "fflate";
import { afterEach, beforeEach, describe, expect, it } from "vitest";
import { BANNER, ICON, makePackage, ORIGINAL, sha, SHOT, text, TRANSLATED } from "../../worker/test/fixtures";
import type { Manifest } from "../../worker/src/validate/package";
import { loadXdelta, type ByteSource } from "../../worker/web/src/builder/xdelta";
import { Hub } from "../src/hub";
import { run } from "../src/run";
import { createServer } from "../src/server";
import { HUB, Store } from "../src/store";

const TID = "PCSB00360";
const ID = "0123456789abcdef";
const TOKEN = `uah_${"a".repeat(32)}`;

function sfo(values: Record<string, string>): Uint8Array {
  const entries = Object.entries(values);
  const keys = Buffer.from(entries.map(([k]) => `${k}\0`).join(""));
  const data = Buffer.from(entries.map(([, v]) => `${v}\0`).join(""));
  const head = Buffer.alloc(20 + 16 * entries.length);
  head.write("\0PSF", 0, "latin1");
  head.writeUInt32LE(0x101, 4);
  head.writeUInt32LE(head.length, 8);
  head.writeUInt32LE(head.length + keys.length, 12);
  head.writeUInt32LE(entries.length, 16);
  let key = 0;
  let at = 0;
  entries.forEach(([k, v], i) => {
    const e = 20 + 16 * i;
    const size = Buffer.byteLength(v) + 1;
    head.writeUInt16LE(key, e);
    head.writeUInt16LE(0x0204, e + 2);
    head.writeUInt32LE(size, e + 4);
    head.writeUInt32LE(size, e + 8);
    head.writeUInt32LE(at, e + 12);
    key += k.length + 1;
    at += size;
  });
  return Buffer.concat([head, keys, data]);
}
const gameSfo = (tid = TID, appVer = "01.00", category = "gd") => sfo({ APP_VER: appVer, CATEGORY: category, TITLE: "New Game", TITLE_ID: tid });

async function put(root: string, files: Record<string, Uint8Array | string>) {
  for (const [path, data] of Object.entries(files)) {
    await mkdir(dirname(join(root, path)), { recursive: true });
    await writeFile(join(root, path), data);
  }
}

// A Hub that remembers what it was asked; `fail` breaks the connection for a path, once per entry.
let calls: { method: string; path: string; auth: string | null; body: unknown }[] = [];
let fail: string[] = [];
let answers: Record<string, () => Response> = {};
const catalog = [{ slug: "old-game", title: "Old Game", kind: "patch", version: "1.0.0", authors: "Side Quest", updated: "", icon: { key: "old-game/icon.png", sha256: "" }, banner: { key: "old-game/banner.jpg", sha256: "" }, variants: [{ region: "EU", tid: TID, app_ver: "01.01" }] }];

const fakeFetch = (async (url: string, init: RequestInit) => {
  const path = new URL(url).pathname;
  const key = `${init.method} ${path}`;
  const body = typeof init.body === "string" ? (JSON.parse(init.body) as unknown) : init.body;
  calls.push({ method: init.method!, path, auth: new Headers(init.headers).get("Authorization"), body });
  const broken = fail.indexOf(key);
  if (broken >= 0) {
    fail.splice(broken, 1);
    throw new TypeError("fetch failed");
  }
  if (answers[key]) return answers[key]();
  if (path === "/v1/catalog") return Response.json({ v: 1, items: catalog });
  if (path === "/v1/f/old-game/icon.png") return new Response(ICON as BodyInit);
  if (path === "/v1/f/old-game/banner.jpg") return new Response(BANNER as BodyInit);
  if (path === "/v1/upload/status") return Response.json({ open: true, reason: null });
  if (key === "POST /v1/submissions") return Response.json({ id: ID, token: TOKEN, slug: "new-game", kind: "new" }, { status: 201 });
  if (path.endsWith("/finalize")) return Response.json({ status: "validating" });
  if (key === `GET /v1/submissions/${ID}`) return Response.json({ slug: "new-game", status: "rejected", reason: "Замало перекладено", issues: [] });
  return new Response(null, { status: 204 });
}) as typeof fetch;

let dir: string;
let client: Client;
let form: Record<string, unknown>;
const consent = { email: "author@example.com", code: "123456", agree: true };
const sent = (method: string, end = "") => calls.filter((c) => c.method === method && c.path.endsWith(end));

async function call(name: string, args: Record<string, unknown>) {
  const result = await client.callTool({ name, arguments: args });
  return { error: result.isError === true, text: (result.content as { text: string }[]).map((c) => c.text).join("\n") };
}

beforeEach(async () => {
  calls = [];
  fail = [];
  answers = {};
  dir = await mkdtemp(join(tmpdir(), "hub-mcp-"));
  await writeFile(join(dir, "package.zip"), await makePackage());
  await writeFile(join(dir, "icon.png"), ICON);
  await writeFile(join(dir, "banner.jpg"), BANNER);
  catalog[0].icon.sha256 = await sha(ICON);
  catalog[0].banner.sha256 = await sha(BANNER);
  form = {
    kind: "new", title: "New Game", version: "1.0.0", authors: "Side Quest", description: "Перекладено всю гру, меню і сюжет.",
    package: join(dir, "package.zip"), icon: join(dir, "icon.png"), banner: join(dir, "banner.jpg"),
  };
  const server = createServer(new Hub("https://hub.example", "test", fakeFetch, 0), new Store(join(dir, "config")), run, "test");
  client = new Client({ name: "test", version: "1" });
  const [a, b] = InMemoryTransport.createLinkedPair();
  await server.connect(b);
  await client.connect(a);
});

afterEach(async () => {
  await client.close();
  await rm(dir, { recursive: true });
});

describe("the store after the hub's move to its own domain", () => {
  it("keeps the submissions made at the old address", async () => {
    const store = new Store(join(dir, "moved"));
    const old = "https://psvita-ua-hub.bolgar-maxym.workers.dev";
    const entry = { id: "0123456789abcdef", token: "t", slug: "s", title: "T", version: "1", created: "", form: "f", uploaded: [], sent: false };
    await store.save({ ...entry, hub: old });
    expect(await store.list(HUB)).toHaveLength(1);
    expect(await store.list("https://hub.example")).toHaveLength(0);

    await store.save({ ...entry, hub: HUB, sent: true }); // the same submission, not a second one
    expect(await store.list(HUB)).toMatchObject([{ hub: HUB, sent: true }]);
    expect(await store.list(old)).toHaveLength(1);
  });
});

describe("find_translation", () => {
  it("finds by title, slug and Title ID", async () => {
    for (const query of ["old game", "old-game", TID]) expect((await call("find_translation", { query })).text).toContain("slug old-game");
    expect((await call("find_translation", { query: "zelda" })).text).toContain("нічого немає");
  });
});

describe("check_submission", () => {
  it("passes a good one and sends nothing", async () => {
    const { error, text } = await call("check_submission", form);
    expect(text).toContain(TID);
    expect(error).toBe(false);
    expect(calls.every((c) => c.method === "GET")).toBe(true);
  });

  it("takes a VPK by link", async () => {
    const { package: _p, ...rest } = form;
    const vpk = { ...rest, format: "vpk", vpk_url: "https://example.com/app.vpk" };
    expect((await call("check_submission", vpk)).error).toBe(false);
    expect((await call("check_submission", { ...vpk, vpk_url: "nope" })).error).toBe(true);
  });

  it("names every problem at once", async () => {
    await writeFile(join(dir, "icon.png"), SHOT);
    const { error, text } = await call("check_submission", { ...form, version: "x", description: "мало", hint: "Вибери 🎮" });
    expect(error).toBe(true);
    expect(text).toMatch(/128×128|PNG/);
    expect(text).toMatch(/Підказка:/);
    expect(text).toMatch(/Версія у форматі/);
    expect(text).toMatch(/Опис: від 20/);
  });

  it("says which file is missing or too big, without reading the big one", async () => {
    await truncate(join(dir, "package.zip"), 60 * 1024 * 1024);
    const { text } = await call("check_submission", { ...form, icon: join(dir, "none.png") });
    expect(text).toContain("none.png: файл не вдалося прочитати");
    expect(text).toContain("60.0 МБ, а можна до 50 МБ");
    expect(text).not.toContain("контрольної суми");
  });

  it("compares with the catalog", async () => {
    expect((await call("check_submission", { ...form, title: "Old Game" })).text).toContain('kind "update"');
    const update = { ...form, kind: "update", slug: "old-game" };
    expect((await call("check_submission", { ...update, version: "1.0" })).text).toContain("Вкажіть нову");
    expect((await call("check_submission", { ...update, version: "1.1.0" })).error).toBe(false);
    await writeFile(join(dir, "package.zip"), await makePackage([{ tid: TID, app_ver: "01.02", region: "EU" }]));
    expect((await call("check_submission", { ...update, version: "1.1.0" })).text).toContain(`${TID} 01.01 немає в новому пакеті`);
  });

  it("keeps the catalog's pictures in an update, only exactly those", async () => {
    const { icon: _i, banner: _b, ...rest } = form;
    expect((await call("check_submission", rest)).text).toContain("icon: вкажіть шлях");
    const update = { ...rest, kind: "update", slug: "old-game", version: "1.1.0" };
    expect((await call("check_submission", update)).error).toBe(false);
    catalog[0].icon.sha256 = "0".repeat(64);
    expect((await call("check_submission", update)).text).toContain("old-game/icon.png");
  });
});

describe("a package from folders", () => {
  let folders: { repatch: string; app: string; patch?: string; new_files?: string[] };
  const check = (edition: object = folders) => {
    const { package: _p, ...rest } = form;
    return call("check_submission", { ...rest, editions: [edition] });
  };
  const source = (bytes: Uint8Array): ByteSource => ({ size: bytes.byteLength, read: (at, n) => bytes.subarray(at, at + n) });

  beforeEach(async () => {
    folders = { repatch: join(dir, "rePatch"), app: join(dir, "app"), patch: join(dir, "patch") };
    await put(folders.app, { "sce_sys/param.sfo": gameSfo(), "text/lang.txt": ORIGINAL, "text/menu.txt": text("the old menu"), "same.bin": text("same") });
    await put(folders.patch!, { "sce_sys/param.sfo": gameSfo(TID, "01.01", "gp"), "text/menu.txt": ORIGINAL });
    await put(join(folders.repatch, TID), { "text/lang.txt": TRANSLATED, "text/menu.txt": TRANSLATED, "same.bin": text("same"), ".DS_Store": "x" });
  });

  it("builds what decodes back to the author's files, the update's first", async () => {
    const { error, text: said } = await check();
    expect(error, said).toBe(false);
    expect(said).toContain(`New Game — ${TID}, версія 01.01, EU`);
    expect(said).toMatch(/пропущено:\n- same\.bin/);
    expect(calls.every((c) => c.method === "GET")).toBe(true);

    const path = /package: (.+\.zip)/.exec(said)![1];
    expect((await stat(path)).mode & 0o777).toBe(0o600);
    const zip = unzipSync(await readFile(path));
    const { variants } = JSON.parse(new TextDecoder().decode(zip["manifest.json"])) as Manifest;
    expect(variants).toMatchObject([{ tid: TID, app_ver: "01.01", region: "EU" }]);
    expect(variants[0].files.map((f) => [f.path, f.kind, f.source])).toEqual([["text/lang.txt", "delta", "app"], ["text/menu.txt", "delta", "patch"]]);
    const xd = await loadXdelta();
    for (const name of ["lang", "menu"]) expect(xd.decode(source(ORIGINAL), zip[`${TID}-0101/text/${name}.txt.vcdiff`]).sha256).toBe(await sha(TRANSLATED));

    expect((await call("submit", { ...form, ...consent, package: path })).error).toBe(false);
    expect(sent("POST", "/v1/submissions")[0].body).toMatchObject({ variants: [{ tid: TID, app_ver: "01.01", region: "EU" }] });
    await check(); // the same folders give the same package
    expect(await readdir(dirname(path))).toHaveLength(1);
  });

  it("takes a file the game does not have only when told it is new", async () => {
    await put(join(folders.repatch, TID), { "text/extra.txt": "нове" });
    const refused = await check();
    expect(refused.error).toBe(true);
    expect(refused.text).toMatch(/оригіналів для 1 файлів: text\/extra\.txt/);
    expect((await check({ ...folders, new_files: ["text/extra.txt"] })).text).toContain("+ text/extra.txt");
  });

  it("says what is wrong with the folders", async () => {
    const { patch: _p, ...noPatch } = folders;
    expect((await check({ ...noPatch, app: folders.patch })).text).toContain("це оновлення, а в app потрібна сама гра");
    expect((await check({ ...folders, patch: folders.app })).text).toContain("це не оновлення гри");
    expect((await check({ ...folders, repatch: folders.app })).text).toContain("потрібна тека rePatch/<Title ID>");
    await put(folders.app, { "sce_sys/param.sfo": gameSfo("PCSE00120") });
    expect((await check()).text).toMatch(/це різні ігри[\s\S]*тека перекладу для PCSB00360, а гра — PCSE00120/);
    await put(folders.app, { "sce_sys/param.sfo": new Uint8Array(512).fill(7) });
    expect((await check()).text).toContain("файли зашифровані");
    expect((await call("check_submission", { ...form, editions: [folders] })).text).toContain("щось одне");
  });

  it("does not follow links out of the translation's folder", async () => {
    await writeFile(join(dir, "secret"), "secret");
    await symlink(join(dir, "secret"), join(folders.repatch, TID, "secret.txt"));
    expect((await check({ ...folders, new_files: ["secret.txt"] })).text).toContain("символьні посилання");
  });

  it("refuses programs, and a translation the same as the game", async () => {
    await put(join(folders.repatch, TID), { "text/extra.txt": new Uint8Array([0x7f, 0x45, 0x4c, 0x46, 1, 1, 1, 0]) });
    expect((await check({ ...folders, new_files: ["text/extra.txt"] })).text).toContain("FORBIDDEN_FORMAT");
    await rm(join(folders.repatch, TID, "text"), { recursive: true });
    expect((await check()).text).toContain("NOTHING_CHANGED");
  });

  it("the built file, run from an address, does it in a thread, with progress, over stdio", async () => {
    const script = await readFile(join(import.meta.dirname, "../dist/index.cjs"));
    const http = createHttpServer(async (request, response) => {
      if (request.url === "/mcp.js") return void response.end(script);
      const answer = await fakeFetch(`http://localhost${request.url}`, { method: request.method });
      response.writeHead(answer.status).end(Buffer.from(await answer.arrayBuffer()));
    });
    await new Promise<void>((resolve) => http.listen(0, "127.0.0.1", resolve));
    const hub = `http://127.0.0.1:${(http.address() as AddressInfo).port}`;
    const stdio = new Client({ name: "test", version: "1" });
    try {
      await stdio.connect(
        new StdioClientTransport({
          command: process.execPath,
          args: ["-e", `fetch('${hub}/mcp.js').then(r=>r.text()).then(eval)`],
          env: { HUB_URL: hub, XDG_CONFIG_HOME: join(dir, "xdg") },
        }),
      );
      const { tools } = await stdio.listTools();
      expect(tools.map((t) => t.name)).toEqual(["find_translation", "check_submission", "request_code", "submit", "submission_status"]);
      const { package: _p, ...rest } = form;
      const progress: number[] = [];
      const result = await stdio.callTool({ name: "check_submission", arguments: { ...rest, editions: [folders] } }, { onprogress: (p) => void progress.push(p.progress) });
      expect(result.isError ?? false, JSON.stringify(result.content)).toBe(false);
      expect(progress.length).toBeGreaterThan(0);
      expect(await readdir(join(dir, "xdg/ps-vita-ua-hub/packages"))).toHaveLength(1);
    } finally {
      await stdio.close();
      http.close();
    }
  });
});

describe("submit", () => {
  it("sends the form with the code, every file, and finalizes", async () => {
    const { error, text } = await call("submit", { ...form, ...consent });
    expect(text).toContain(`#${ID}`);
    expect(error).toBe(false);
    expect(sent("POST", "/v1/submissions")[0].body).toMatchObject({ email_code: "123456", agree: true, email: "author@example.com", variants: [{ tid: TID, app_ver: "01.01", region: "EU" }] });
    expect(sent("PUT").map((c) => c.path.split("/").at(-1))).toEqual(["patch", "icon", "banner"]);
    expect(sent("PUT").every((c) => c.auth === `Bearer ${TOKEN}`)).toBe(true);
    expect(sent("POST", "/finalize")).toHaveLength(1);
    expect((await stat(join(dir, "config/submissions.json"))).mode & 0o777).toBe(0o600);
  });

  it("refuses without consent or a code", async () => {
    const { agree: _a, ...noAgree } = consent;
    const { code: _c, ...noCode } = consent;
    for (const args of [noAgree, { ...consent, agree: false }, noCode]) expect((await call("submit", { ...form, ...args })).error).toBe(true);
    expect(sent("POST")).toEqual([]);
  });

  it("keeps a bad package on this computer", async () => {
    await writeFile(join(dir, "package.zip"), await makePackage(undefined, (_m, files) => (files["PCSB00360-0101/eboot.self"] = text("game"))));
    expect((await call("submit", { ...form, ...consent })).error).toBe(true);
    expect(sent("POST")).toEqual([]);
  });

  it("goes on where it broke, without a new code or the files already there", async () => {
    fail = Array(3).fill(`PUT /v1/submissions/${ID}/banner`) as string[];
    const first = await call("submit", { ...form, ...consent });
    expect(first.error).toBe(true);
    expect(first.text).toContain("без нового коду");

    calls = [];
    const { code: _c, ...noCode } = consent;
    expect((await call("submit", { ...form, ...noCode })).error).toBe(false);
    expect(sent("POST", "/v1/submissions")).toEqual([]);
    expect(sent("PUT").map((c) => c.path.split("/").at(-1))).toEqual(["banner"]);

    calls = []; // it is over: the same again is a new submission
    expect((await call("submit", { ...form, ...noCode })).text).toContain("Потрібен код");
  });

  it("does not go on with another text", async () => {
    fail = Array(3).fill(`PUT /v1/submissions/${ID}/patch`) as string[];
    await call("submit", { ...form, ...consent });
    const { code: _c, ...noCode } = consent;
    expect((await call("submit", { ...form, ...noCode, authors: "Someone Else" })).text).toContain("Потрібен код");
  });

  it("knows a finalize whose answer was lost", async () => {
    fail = [`POST /v1/submissions/${ID}/finalize`];
    answers[`GET /v1/submissions/${ID}`] = () => Response.json({ status: "validating", issues: [] });
    expect((await call("submit", { ...form, ...consent })).error).toBe(false);
  });

  it("passes on the Hub's refusal", async () => {
    answers["POST /v1/submissions"] = () => Response.json({ error: "BAD_CODE", message: "Код не підходить." }, { status: 403 });
    expect(await call("submit", { ...form, ...consent })).toMatchObject({ error: true, text: "BAD_CODE: Код не підходить." });
  });
});

describe("the rest", () => {
  it("asks for a code only while the Hub takes submissions", async () => {
    expect((await call("request_code", { email: " Author@Example.com " })).error).toBe(false);
    expect(sent("POST", "/code")[0].body).toEqual({ email: "author@example.com" });
    answers["GET /v1/upload/status"] = () => Response.json({ open: false, reason: "busy" });
    expect((await call("request_code", { email: "author@example.com" })).error).toBe(true);
    expect(sent("POST", "/code")).toHaveLength(1);
  });

  it("tells what became of the submissions", async () => {
    expect((await call("submission_status", {})).text).toContain("ще нічого не надсилали");
    await call("submit", { ...form, ...consent });
    expect((await call("submission_status", { id: `#${ID}` })).text).toMatch(/відхилено\nПричина: Замало перекладено/);
  });

  it("does not overwrite a damaged file of tokens", async () => {
    await call("submit", { ...form, ...consent });
    await writeFile(join(dir, "config/submissions.json"), "{broken");
    expect((await call("submit", { ...form, ...consent })).text).toContain("пошкоджено");
    expect(await readFile(join(dir, "config/submissions.json"), "utf8")).toBe("{broken");
  });

  it("takes only https, or this computer", () => {
    for (const url of ["http://hub.example", "ftp://x", "nope"]) expect(() => new Hub(url, "1")).toThrow("HUB_URL");
    expect(new Hub("http://localhost:8787/", "1").url).toBe("http://localhost:8787");
  });
});
