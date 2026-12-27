import { describe, expect, it } from "vitest";
import type { CatalogItem } from "../web/src/api";
import { applyView, DEFAULT_VIEW, isFiltered, readView, writeView, type CatalogView } from "../web/src/catalogView";

function item(slug: string, over: Partial<CatalogItem> = {}, region = "EU"): CatalogItem {
  return {
    slug, title: slug, kind: "patch", version: "1.0", released: null, added: "2026-10-01T00:00:00Z", updated: "2026-10-01T00:00:00Z",
    description: null, changelog: null, authors: null, authors_url: null, text: 100, textures: null, voice: false, hint: null, installs: 0,
    banner: null, icon: null, web_image: null, screenshots: [], variants: [{ region, tid: "PCSB00000", app_ver: "01.00" }], ...over,
  };
}

const ITEMS = [
  item("Zelda", { added: "2026-10-05T00:00:00Z", updated: "2026-12-20T10:00:00Z", installs: 5, textures: 40 }),
  item("Kirby", { added: "2026-12-01T00:00:00Z", updated: "2026-12-01T00:00:00Z", installs: 50, text: 80, textures: 0 }, "US"),
  item("Bravely", { added: "2026-11-01T00:00:00Z", updated: "2026-11-01T00:00:00Z", installs: 5, kind: "vpk", authors: "Side Quest", variants: [] }),
];

const slugs = (view: Partial<CatalogView>, items = ITEMS) => applyView(items, { ...DEFAULT_VIEW, ...view }).map((i) => i.slug);

describe("catalog view", () => {
  it("sorts, with equal ones by title", () => {
    expect(slugs({})).toEqual(["Bravely", "Kirby", "Zelda"]);
    expect(slugs({ sort: "new" })).toEqual(["Kirby", "Bravely", "Zelda"]);
    expect(slugs({ sort: "updated" })).toEqual(["Zelda", "Kirby", "Bravely"]);
    expect(slugs({ sort: "popular" })).toEqual(["Kirby", "Bravely", "Zelda"]);
  });

  it("sorts by the update date when the catalog has no date added", () => {
    const old = ITEMS.map(({ added: _, ...rest }) => rest);
    expect(slugs({ sort: "new" }, old)).toEqual(["Zelda", "Kirby", "Bravely"]);
  });

  it("filters by each choice and by all of them together", () => {
    expect(slugs({ kind: "vpk" })).toEqual(["Bravely"]);
    expect(slugs({ region: "US" })).toEqual(["Bravely", "Kirby"]); // a VPK runs on any console: it is in each
    expect(slugs({ ready: "text" })).toEqual(["Bravely", "Zelda"]);
    expect(slugs({ ready: "textures" })).toEqual(["Zelda"]);
    expect(slugs({ query: " side quest " })).toEqual(["Bravely"]);
    expect(slugs({ region: "US", kind: "patch", ready: "text" })).toEqual([]);
  });

  it("keeps the view in the address", () => {
    const view: CatalogView = { query: "зельда", region: "EU", kind: "patch", ready: "text", sort: "popular" };
    expect(readView(writeView("", view))).toEqual(view);
    expect(writeView("?sort=new", DEFAULT_VIEW)).toBe("");
    expect(writeView("?utm_source=tg&kind=vpk", { ...DEFAULT_VIEW, sort: "new" })).toBe("?utm_source=tg&sort=new");
  });

  it("ignores unknown values in the address", () => {
    expect(readView("?sort=toString&kind=zip&ready=")).toEqual(DEFAULT_VIEW);
  });

  it("does not call sorting a filter", () => {
    expect(isFiltered({ ...DEFAULT_VIEW, sort: "new" })).toBe(false);
    expect(isFiltered({ ...DEFAULT_VIEW, kind: "vpk" })).toBe(true);
  });
});
