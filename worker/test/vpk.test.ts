import { SELF } from "cloudflare:test";
import { env } from "cloudflare:workers";
import { beforeEach, describe, expect, it } from "vitest";
import type { Upstream } from "../src/link";
import { serveVpk } from "../src/vpk";

const SHA = "d".repeat(64);
const URL_ = "https://github.com/someone/game/releases/download/v1.0/game.vpk";

async function seed(slug: string, { kind = "vpk", published = 1, broken = false } = {}) {
  await env.DB.prepare(
    `INSERT INTO translations (slug, title, version, released_at, authors, published, kind, vpk_url, vpk_size, vpk_sha256, vpk_title_id, link_broken_at)
     VALUES (?, 'Гра', '1.0.0', '2026-12-18', 'Автор', ?, ?, ?, 4096, ?, 'VITA00042', ?)`,
  )
    .bind(slug, published, kind, kind === "vpk" ? URL_ : null, SHA, broken ? "2026-12-18T00:00:00Z" : null)
    .run();
}

// The author's server: 4096 bytes, honouring one Range.
function server(calls: { url: string; range: string | null }[] = []): Upstream {
  return async (url, init) => {
    const range = new Headers(init.headers).get("Range");
    calls.push({ url, range });
    const from = range ? Number(/bytes=(\d+)-/.exec(range)![1]) : 0;
    const body = new Uint8Array(4096 - from).fill(7);
    return range
      ? new Response(body, { status: 206, headers: { "Content-Range": `bytes ${from}-4095/4096`, "Content-Length": String(body.length) } })
      : new Response(body, { headers: { "Content-Length": "4096" } });
  };
}

describe("GET /v1/vpk/<slug>", () => {
  beforeEach(async () => {
    await env.DB.exec("DELETE FROM variant_files; DELETE FROM screenshots; DELETE FROM variants; DELETE FROM translations;");
  });

  it("streams the program from the link kept in D1, resuming with Range", async () => {
    await seed("homebrew");
    const calls: { url: string; range: string | null }[] = [];
    const whole = await serveVpk(new Request("https://hub/v1/vpk/homebrew"), env.DB, "homebrew", server(calls));
    expect(whole.status).toBe(200);
    expect((await whole.arrayBuffer()).byteLength).toBe(4096);
    const rest = await serveVpk(new Request("https://hub/v1/vpk/homebrew", { headers: { Range: "bytes=1000-" } }), env.DB, "homebrew", server(calls));
    expect(rest.status).toBe(206);
    expect(rest.headers.get("Content-Range")).toBe("bytes 1000-4095/4096");
    expect((await rest.arrayBuffer()).byteLength).toBe(3096);
    expect(calls.map((c) => c.url)).toEqual([URL_, URL_]);
  });

  it("serves nothing but a published, working VPK", async () => {
    await seed("game", { kind: "patch" });
    await seed("draft", { published: 0 });
    await seed("broken", { broken: true });
    for (const slug of ["game", "draft", "broken", "missing", "../x"]) {
      expect((await serveVpk(new Request(`https://hub/v1/vpk/${slug}`), env.DB, slug, server())).status).toBe(404);
    }
  });

  it("says what is wrong when the author's file changed size", async () => {
    await seed("homebrew");
    const other: Upstream = async () => new Response(new Uint8Array(10), { headers: { "Content-Length": "10" } });
    const response = await serveVpk(new Request("https://hub/v1/vpk/homebrew"), env.DB, "homebrew", other);
    expect(response.status).toBe(502);
    expect(response.headers.get("X-Fallback-Error")).toBe("size-10");
  });

  it("lists the program in the catalog with what the app checks, and no game builds", async () => {
    await seed("homebrew");
    const catalog = (await (await SELF.fetch("https://hub/v1/catalog")).json()) as { items: Record<string, unknown>[] };
    const item = catalog.items.find((i) => i.slug === "homebrew")!;
    expect(item.kind).toBe("vpk");
    expect(item.vpk).toEqual({ url: URL_, size: 4096, sha256: SHA, tid: "VITA00042" });
    expect(item.variants).toEqual([]);
  });
});
