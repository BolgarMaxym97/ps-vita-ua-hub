import { zipSync } from "fflate";
import { describe, expect, it } from "vitest";
import { checkImage } from "../src/validate/content";
import { cleanJpeg, deepCheck } from "../src/validate/deep";
import { checkPackage, checkStructure, LIMITS } from "../src/validate/package";
import { readSfo } from "../src/validate/sfo";
import { readVcdiff } from "../src/validate/vcdiff";
import { readVpk, vpkIssues } from "../src/validate/vpk";
import { readDirectory } from "../src/validate/zip";
import { BANNER, DELTA, ICON, LZMA_DELTA, makePackage, sha, SHOT, text, TRANSLATED, WEB } from "./fixtures";

async function check(pkg: Uint8Array) {
  return checkPackage(pkg, readDirectory(pkg), sha);
}
const codes = (issues: { code: string }[]) => issues.map((i) => i.code);

// A param.sfo with string entries, as the console's games and programs carry.
function sfo(values: Record<string, string>): Uint8Array {
  const keys = Object.keys(values);
  const keyBytes = keys.map((k) => text(`${k}\0`));
  const dataBytes = keys.map((k) => text(`${values[k]}\0`));
  const keyTable = 20 + 16 * keys.length;
  const keyLen = keyBytes.reduce((n, k) => n + k.byteLength, 0);
  const dataTable = keyTable + keyLen + ((4 - (keyLen % 4)) % 4);
  const out = new Uint8Array(dataTable + dataBytes.reduce((n, d) => n + d.byteLength, 0));
  const view = new DataView(out.buffer);
  out.set([0, 0x50, 0x53, 0x46]);
  view.setUint32(4, 0x101, true);
  view.setUint32(8, keyTable, true);
  view.setUint32(12, dataTable, true);
  view.setUint32(16, keys.length, true);
  let k = 0;
  let d = 0;
  keys.forEach((_, i) => {
    const e = 20 + 16 * i;
    view.setUint16(e, k, true);
    view.setUint16(e + 2, 0x0204, true);
    view.setUint32(e + 4, dataBytes[i].byteLength, true);
    view.setUint32(e + 8, dataBytes[i].byteLength, true);
    view.setUint32(e + 12, d, true);
    out.set(keyBytes[i], keyTable + k);
    out.set(dataBytes[i], dataTable + d);
    k += keyBytes[i].byteLength;
    d += dataBytes[i].byteLength;
  });
  return out;
}

describe("VCDIFF", () => {
  it("reads xdelta3's DJW delta: its result size and how much of the original it reads", () => {
    const info = readVcdiff(DELTA);
    expect(typeof info).toBe("object");
    if (typeof info === "string") return;
    expect(info.targetSize).toBe(TRANSLATED.byteLength);
    expect(info.secondary).toBe("djw");
    expect(info.checksums).toBe(true);
  });

  it("refuses LZMA, a damaged header and a cut-off delta", () => {
    expect(readVcdiff(LZMA_DELTA)).toMatch(/LZMA/);
    expect(readVcdiff(text("not a delta at all"))).toEqual(expect.any(String));
    expect(readVcdiff(DELTA.subarray(0, DELTA.byteLength - 10))).toEqual(expect.any(String));
  });
});

describe("the package", () => {
  it("passes as the upload page builds it, with several editions of the game", async () => {
    const pkg = await makePackage([
      { tid: "PCSF00021", app_ver: "01.22", region: "EU" },
      { tid: "PCSA00017", app_ver: "01.22", region: "US" },
    ]);
    const report = await check(pkg);
    expect(report.issues).toEqual([]);
    expect(report.files.map((f) => f.name)).toEqual([
      "PCSF00021-0122/text/lang.txt.vcdiff", "PCSF00021-0122/text/extra.txt",
      "PCSA00017-0122/text/lang.txt.vcdiff", "PCSA00017-0122/text/extra.txt",
    ]);
    expect(checkStructure(readDirectory(pkg)).folders).toEqual(["PCSA00017-0122", "PCSF00021-0122"]);
  });

  it("refuses an LZMA delta even when the manifest names it right", async () => {
    const lzmaSha = await sha(LZMA_DELTA);
    const pkg = await makePackage(undefined, (m, files) => {
      files["PCSB00360-0101/text/lang.txt.vcdiff"] = LZMA_DELTA;
      Object.assign(m.variants[0].files[0], { size: LZMA_DELTA.byteLength, sha256: lzmaSha });
    });
    const report = await check(pkg);
    expect(codes(report.issues)).toEqual(["BAD_DELTA"]);
    expect(report.issues[0].message).toMatch(/LZMA/);
  });

  it("refuses a delta that builds another size than the manifest says", async () => {
    const pkg = await makePackage(undefined, (m) => {
      m.variants[0].files[0].dst.size += 1;
    });
    expect(codes((await check(pkg)).issues)).toContain("BAD_DELTA");
  });

  it("refuses a program among the new files, by name and by content", async () => {
    const self = new Uint8Array([0x53, 0x43, 0x45, 0x00, 1, 2, 3, 4, 5, 6, 7, 8]);
    const byContent = await makePackage(undefined, (m, files) => {
      files["PCSB00360-0101/text/extra.txt"] = self;
      Object.assign(m.variants[0].files[1], { size: self.byteLength, dst: { size: self.byteLength, sha256: "" } });
    });
    // the hashes are fixed up after the change, so only the content is wrong
    const fixed = await fixHashes(byContent);
    expect(codes((await check(fixed)).issues)).toContain("FORBIDDEN_FORMAT");

    const byName = zipSync({ "manifest.json": text("{}"), "PCSB00360-0101/eboot.self": self });
    expect(codes(checkStructure(readDirectory(byName)).issues)).toContain("FORBIDDEN_TYPE");
  });

  it("refuses traversal, files outside a game folder and a file the manifest does not name", async () => {
    expect(codes(checkStructure(readDirectory(zipSync({ "manifest.json": text("{}"), "../evil.txt": text("x") }))).issues)).toContain("UNSAFE_PATH");
    expect(codes(checkStructure(readDirectory(zipSync({ "manifest.json": text("{}"), "rePatch/PCSB00360/a.txt": text("x") }))).issues)).toContain("NOT_A_PACKAGE");
    const extra = await makePackage(undefined, (_m, files) => {
      files["PCSB00360-0101/text/more.txt"] = text("x");
    });
    expect(codes((await check(extra)).issues)).toEqual(["EXTRA_FILE"]);
    const missing = await makePackage(undefined, (_m, files) => {
      delete files["PCSB00360-0101/text/extra.txt"];
    });
    expect(codes((await check(missing)).issues)).toEqual(["MISSING_FILE"]);
  });

  it("refuses more entries than publishing can copy", () => {
    const many: Record<string, Uint8Array> = { "manifest.json": text("{}") };
    for (let i = 0; i <= LIMITS.entries; i++) many[`PCSB00360-0101/f${i}.txt`] = text("x");
    expect(codes(checkStructure(readDirectory(zipSync(many))).issues)).toContain("TOO_MANY_FILES");
  });

  it("warns the moderator about the game's code", async () => {
    const pkg = await fixHashes(
      await makePackage(undefined, (m, files) => {
        files["PCSB00360-0101/eboot.bin.vcdiff"] = files["PCSB00360-0101/text/lang.txt.vcdiff"];
        delete files["PCSB00360-0101/text/lang.txt.vcdiff"];
        m.variants[0].files[0].path = "eboot.bin";
      }),
    );
    const report = await check(pkg);
    expect(report.issues.filter((i) => i.level === "error")).toEqual([]);
    expect(codes(report.issues)).toContain("SENSITIVE_PATH");
  });
});

// Recomputes every file's size and sha256 in the manifest from the package itself.
async function fixHashes(pkg: Uint8Array): Promise<Uint8Array> {
  const { unzipSync } = await import("fflate");
  const files = unzipSync(pkg);
  const manifest = JSON.parse(new TextDecoder().decode(files["manifest.json"]));
  for (const v of manifest.variants) {
    for (const f of v.files) {
      const data = files[`${v.tid}-${v.app_ver.replace(".", "")}/${f.path}${f.kind === "delta" ? ".vcdiff" : ""}`];
      f.size = data.byteLength;
      f.sha256 = await sha(data);
      if (f.kind === "new") f.dst = { size: data.byteLength, sha256: f.sha256 };
    }
  }
  files["manifest.json"] = text(JSON.stringify(manifest)) as Uint8Array<ArrayBuffer>;
  return zipSync(files) as Uint8Array<ArrayBuffer>;
}

describe("the full check", () => {
  it("unpacks every file for publishing and lists them for the moderator", async () => {
    const pkg = await makePackage();
    const result = await deepCheck(pkg, [{ tid: "PCSB00360", app_ver: "01.01" }], ICON, BANNER, [SHOT], WEB);
    expect(result.issues).toEqual([]);
    expect(result.ok).toBe(true);
    expect(result.files.map((f) => f.name)).toEqual(["PCSB00360-0101/text/lang.txt.vcdiff", "PCSB00360-0101/text/extra.txt"]);
    expect(result.stats).toMatchObject({ deltas: 1, newFiles: 1 });
    expect(result.tree).toMatch(/^PCSB00360 v01\.01 EU {2}\(2 файли/);
    expect(result.tree).toContain("Δ text/lang.txt");
    expect(result.shots).toHaveLength(1);
    expect(result.web?.type).toBe("jpg");
  });

  it("fails a package for other games than the form names", async () => {
    const result = await deepCheck(await makePackage(), [{ tid: "PCSE00001", app_ver: "01.00" }], ICON, BANNER);
    expect(codes(result.issues)).toEqual(["TID_MISMATCH"]);
    expect(result.ok).toBe(false);
  });

  it("checks the pictures' type and size", () => {
    expect(checkImage("banner", BANNER)).toEqual([]);
    expect(checkImage("shot", SHOT)).toEqual([]);
    expect(codes(checkImage("banner", SHOT))).toEqual(["IMAGE_SIZE"]);
    expect(codes(checkImage("icon", BANNER))).toEqual(["NOT_PICTURE"]);
    expect(cleanJpeg(BANNER)).toBeInstanceOf(Uint8Array);
  });
});

describe("param.sfo", () => {
  it("reads the Title ID, APP_VER and name", () => {
    expect(readSfo(sfo({ APP_VER: "01.01", CATEGORY: "gd", TITLE: "Rayman Legends", TITLE_ID: "PCSB00360" }))).toEqual({
      tid: "PCSB00360", appVer: "01.01", title: "Rayman Legends", category: "gd",
    });
    expect(readSfo(text("encrypted bytes, not an sfo"))).toBeNull();
  });
});

describe("a VPK", () => {
  const vpk = (tid: string, extra: Record<string, Uint8Array> = { "eboot.bin": text("ELF") }) =>
    zipSync({ ...extra, "sce_sys/param.sfo": sfo({ TITLE_ID: tid, TITLE: "Тест", APP_VER: "01.00" }) });
  const read = (bytes: Uint8Array) => readVpk((offset, length) => bytes.subarray(offset, offset + length), bytes.byteLength);

  it("gives its Title ID and name", () => {
    expect(read(vpk("VITA00001"))).toMatchObject({ tid: "VITA00001", title: "Тест", appVer: "01.00" });
  });

  it("refuses one without eboot.bin, and a retail or system Title ID", () => {
    expect(read(vpk("VITA00001", {}))).toMatch(/eboot\.bin/);
    const retail = read(vpk("PCSB00360"));
    expect(typeof retail).toBe("object");
    if (typeof retail === "object") expect(codes(vpkIssues(retail))).toEqual(["VPK_RETAIL_TID"]);
    const system = read(vpk("NPXS10000"));
    if (typeof system === "object") expect(codes(vpkIssues(system))).toEqual(["VPK_SYSTEM_TID"]);
    expect(read(text("not a zip"))).toMatch(/ZIP/);
  });
});
