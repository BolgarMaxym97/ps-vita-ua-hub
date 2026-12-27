import { SELF } from "cloudflare:test";
import { env } from "cloudflare:workers";
import { beforeEach, describe, expect, it } from "vitest";

const URL = "https://hub.example/v1/catalog";
const SHA = (c: string) => c.repeat(64);

// A made-up game with two builds: EU 01.01 patches one file of the update and one of the game
// and adds a new one; US 01.00 patches the game only.
async function seedGame(published = 1) {
  await env.DB.batch([
    env.DB.prepare(
      `INSERT INTO translations (slug, title, version, released_at, authors, text_pct, voice, hint, icon_sha256, published)
       VALUES ('test-game', 'Test Game', '1.2.0', '2026-12-11', 'Хтось', 100, 1, 'Вибери English', ?, ?)`,
    ).bind(SHA("1"), published),
    env.DB.prepare(`INSERT INTO variants (id, slug, title_id, app_ver, region) VALUES (1, 'test-game', 'ABCD12345', '01.01', 'EU')`),
    env.DB.prepare(`INSERT INTO variants (id, slug, title_id, app_ver, region) VALUES (2, 'test-game', 'ABCD54321', '01.00', 'US')`),
    file(1, "data/text.bin", "delta", "patch", 1000, 900),
    file(1, "data/video/intro.mp4", "delta", "app", 5000, 300),
    file(1, "data/extra.txt", "new", null, null, 40),
    file(2, "data/text.bin", "delta", "app", 1100, 950),
    env.DB.prepare(`INSERT INTO screenshots (slug, position, sha256, caption) VALUES ('test-game', 2, ?, 'Меню')`).bind(SHA("2")),
  ]);
}

function file(variant: number, path: string, kind: string, source: string | null, srcSize: number | null, size: number) {
  const tid = variant === 1 ? "ABCD12345-0101" : "ABCD54321-0100";
  const key = `test-game/1.2.0/${tid}/${path}${kind === "delta" ? ".vcdiff" : ""}`;
  return env.DB.prepare(
    `INSERT INTO variant_files (variant_id, path, kind, source, src_size, src_sha256, dst_size, dst_sha256, key, size, sha256)
     VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
  ).bind(variant, path, kind, source, srcSize, srcSize === null ? null : SHA("a"), (srcSize ?? 0) + 10, SHA("b"), key, size, SHA("c"));
}

describe("GET /v1/catalog", () => {
  beforeEach(async () => {
    await env.DB.exec(
      "DELETE FROM variant_files; DELETE FROM screenshots; DELETE FROM variants; DELETE FROM translations; DELETE FROM hub_files; DELETE FROM hub_releases; DELETE FROM events;",
    );
  });

  it("keeps the date it was added when an update comes", async () => {
    await seedGame();
    await env.DB.exec("UPDATE catalog_events SET at = '2026-12-12T00:00:00Z' WHERE slug = 'test-game'");
    await env.DB.exec("UPDATE translations SET version = '1.3.0', updated_at = '2026-12-20T00:00:00Z' WHERE slug = 'test-game'");

    const catalog = (await (await SELF.fetch(URL)).json()) as { items: any[] };

    expect(catalog.items[0]).toMatchObject({ version: "1.3.0", added: "2026-12-12T00:00:00Z", updated: "2026-12-20T00:00:00Z" });
  });

  it("lists a translation with its variants and their files", async () => {
    await seedGame();

    const response = await SELF.fetch(URL);

    expect(response.status).toBe(200);
    const catalog = (await response.json()) as { v: number; app: string; hub: unknown; items: any[] };
    expect(catalog).toMatchObject({ v: 1, app: "1.0.0", hub: null });
    expect(catalog.items).toHaveLength(1);
    const item = catalog.items[0];
    expect(item).toMatchObject({
      slug: "test-game",
      version: "1.2.0",
      text: 100,
      voice: true,
      hint: "Вибери English",
      installs: 0,
      icon: { key: "test-game/icon.png", sha256: SHA("1") },
      banner: null,
      screenshots: [{ key: "test-game/shots/2.jpg", sha256: SHA("2"), caption: "Меню" }],
    });
    expect(item.variants).toHaveLength(2);

    const eu = item.variants[0];
    expect(eu).toMatchObject({ tid: "ABCD12345", app_ver: "01.01", region: "EU" });
    expect(eu.files.map((f: any) => f.path)).toEqual(["data/extra.txt", "data/text.bin", "data/video/intro.mp4"]);
    expect(eu.files[1]).toEqual({
      path: "data/text.bin",
      kind: "delta",
      source: "patch",
      src: { size: 1000, sha256: SHA("a") },
      dst: { size: 1010, sha256: SHA("b") },
      key: "test-game/1.2.0/ABCD12345-0101/data/text.bin.vcdiff",
      size: 900,
      sha256: SHA("c"),
    });
    // a new file has nothing to be built from
    expect(eu.files[0]).not.toHaveProperty("source");
    expect(eu.files[0]).not.toHaveProperty("src");
    expect(eu.files[2].source).toBe("app");
    // every result plus every download: (1010 + 900) + (5010 + 300) + (10 + 40)
    expect(eu.space).toBe(7270);

    expect(item.variants[1]).toMatchObject({ tid: "ABCD54321", app_ver: "01.00", region: "US" });
    expect(item.variants[1].files).toHaveLength(1);
  });

  it("answers 304 when the console already has this catalog", async () => {
    await seedGame();
    const first = await SELF.fetch(URL);
    await first.arrayBuffer();

    const second = await SELF.fetch(URL, { headers: { "If-None-Match": first.headers.get("ETag")! } });

    expect(second.status).toBe(304);
  });

  it("leaves drafts out", async () => {
    await seedGame(0);

    const catalog = (await (await SELF.fetch(URL)).json()) as { items: unknown[] };

    expect(catalog.items).toEqual([]);
  });

  it("counts consoles that installed a translation", async () => {
    await seedGame();
    await env.DB.exec(
      "INSERT INTO events (install_id, event, app_version, slug) VALUES ('AAAAAAAA', 'install', '1.0.0', 'test-game'), ('AAAAAAAA', 'update', '1.0.0', 'test-game'), ('BBBBBBBB', 'install', '1.0.0', 'test-game'), ('CCCCCCCC', 'remove', '1.0.0', 'test-game');",
    );

    const catalog = (await (await SELF.fetch(URL)).json()) as { items: any[] };

    expect(catalog.items[0].installs).toBe(2);
  });

  it("offers the newest published Hub release with its files", async () => {
    await env.DB.batch([
      env.DB.prepare(`INSERT INTO hub_releases (version, min_version, notes, published) VALUES ('1.9.0', NULL, 'old', 1)`),
      env.DB.prepare(`INSERT INTO hub_releases (version, min_version, notes, published) VALUES ('1.10.0', '1.2.0', 'new', 1)`),
      env.DB.prepare(`INSERT INTO hub_releases (version, notes, published) VALUES ('2.0.0', 'draft', 0)`),
      env.DB.prepare(`INSERT INTO hub_files (version, path, size, sha256) VALUES ('1.10.0', 'eboot.bin', 100, ?)`).bind(SHA("d")),
      env.DB.prepare(`INSERT INTO hub_files (version, path, size, sha256) VALUES ('1.10.0', 'sce_sys/icon0.png', 5, ?)`).bind(SHA("e")),
      env.DB.prepare(`INSERT INTO hub_files (version, path, size, sha256) VALUES ('1.9.0', 'eboot.bin', 90, ?)`).bind(SHA("f")),
    ]);

    const catalog = (await (await SELF.fetch(URL)).json()) as { hub: any };

    expect(catalog.hub).toEqual({
      version: "1.10.0",
      min_version: "1.2.0",
      notes: "new",
      released: null,
      files: [
        { path: "eboot.bin", key: "hub/1.10.0/eboot.bin", size: 100, sha256: SHA("d") },
        { path: "sce_sys/icon0.png", key: "hub/1.10.0/sce_sys/icon0.png", size: 5, sha256: SHA("e") },
      ],
    });
  });

  it("refuses rows the app could not use", async () => {
    await seedGame();
    const bad = [
      `INSERT INTO variants (slug, title_id, app_ver, region) VALUES ('test-game', 'abcd12345', '01.01', 'EU')`,
      `INSERT INTO variants (slug, title_id, app_ver, region) VALUES ('test-game', 'ABCD12345', '1.01', 'EU')`,
      `INSERT INTO variants (slug, title_id, app_ver, region) VALUES ('test-game', 'ABCD12345', '01.02', 'EUR')`,
      // a delta without its original, a new file with one, a path climbing out of rePatch
      `INSERT INTO variant_files (variant_id, path, kind, dst_size, dst_sha256, key, size, sha256) VALUES (1, 'a', 'delta', 1, '${SHA("a")}', 'k1', 1, '${SHA("a")}')`,
      `INSERT INTO variant_files (variant_id, path, kind, source, src_size, src_sha256, dst_size, dst_sha256, key, size, sha256) VALUES (1, 'b', 'new', 'app', 1, '${SHA("a")}', 1, '${SHA("a")}', 'k2', 1, '${SHA("a")}')`,
      `INSERT INTO variant_files (variant_id, path, kind, dst_size, dst_sha256, key, size, sha256) VALUES (1, '../x', 'new', 1, '${SHA("a")}', 'k3', 1, '${SHA("a")}')`,
      `INSERT INTO translations (slug, title, version) VALUES ('hub', 'x', '1.0.0')`,
    ];
    for (const sql of bad) await expect(env.DB.exec(sql), sql).rejects.toThrow();
  });
});
