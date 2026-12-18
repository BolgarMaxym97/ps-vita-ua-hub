import { describe, expect, it, vi } from "vitest";
import { zipSync, strToU8 } from "fflate";
import { expand, readTranslation, translation } from "../src/builder/archive";
import { catalogPictures } from "../src/catalogPictures";
import { sha256 } from "../src/submissions";
import type { CatalogItem } from "../src/api";

function archive(names: string[], level: 0 | 6 = 0) {
  const zip = zipSync(Object.fromEntries(names.map(name => [name, strToU8("Україна")])), { level });
  return new File([zip], "translation.zip");
}

describe("rePatch", () => {
  it.each([0, 6] as const)("reads one nested entry and checks its CRC (level %s)", async level => {
    const input = await readTranslation(archive(["__MACOSX/._file", "ua/v1/rePatch/PCSB00079/data/test.bin"], level));
    expect(input.tid).toBe("PCSB00079");
    expect([...input.files.keys()]).toEqual(["data/test.bin"]);
    const entry = input.files.get("data/test.bin")!;
    if (!("data" in entry)) throw new Error("Expected a packed entry");
    expect(await (await expand(entry)).text()).toBe("Україна");
    await expect(expand({ ...entry, crc32: 0 })).rejects.toThrow();
    await expect(expand({ ...entry, size: 1 })).rejects.toThrow();
  });

  it("keeps relative paths and accepts a Title ID from the archive name", () => {
    const files = new Map([["data/test.bin", new File([], "test.bin")]]);
    expect(translation("PCSB00079.zip", files).tid).toBe("PCSB00079");
    expect(translation("plain.zip", files).files.has("data/test.bin")).toBe(true);
  });

  it("does not take a lower-case game folder for the Title ID", () => {
    const files = new Map([["data/abcd12345/a.bin", new File([], "a.bin")], ["data/b.bin", new File([], "b.bin")]]);
    const input = translation("plain.zip", files);
    expect(input.tid).toBe("");
    expect([...input.files.keys()]).toEqual(["data/abcd12345/a.bin", "data/b.bin"]);
  });

  it.each([
    ["../file"], ["data/../../file"], ["manifest.json"], ["a", "A"],
    ["PCSB00079/a", "PCSB00080/a"], ["sce_sys/param.sfo"],
  ])("rejects ambiguous or unsafe input %s", async (...paths) => {
    await expect(readTranslation(archive(paths))).rejects.toThrow();
  });
});

it("checks catalog image hashes, preserves captions and rejects a changed file", async () => {
  const bytes = new Uint8Array([255,216,255,192,0,11,8,2,32,3,192,0,0,0,0,255,217]);
  const ref = { key: "game/shots/1.jpg", sha256: await sha256(bytes.buffer), caption: "Меню" };
  const item = { icon: null, banner: null, web_image: null, screenshots: [ref] } as CatalogItem;
  vi.stubGlobal("fetch", async () => new Response(bytes));
  try {
    const [,,, shots] = await catalogPictures("/v1", item);
    expect(shots[0].caption).toBe("Меню");
    expect(shots[0].picture?.sha256).toBe(ref.sha256);
    ref.sha256 = "invalid";
    await expect(catalogPictures("/v1", item)).rejects.toThrow();
  } finally {
    vi.unstubAllGlobals();
  }
});
