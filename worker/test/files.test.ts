import { SELF } from "cloudflare:test";
import { env } from "cloudflare:workers";
import { beforeAll, describe, expect, it } from "vitest";
import { isFileKey } from "../src/files";

const KEY = "test-game/1.2.0/ABCD12345-0101/data/text.bin.vcdiff";
const URL = `https://hub.example/v1/f/${KEY}`;
const BYTES = new Uint8Array(1000).map((_, i) => i % 251);

describe("GET /v1/f/<key>", () => {
  beforeAll(async () => {
    await env.FILES.put(KEY, BYTES);
    await env.FILES.put("test-game/icon.png", new Uint8Array([0x89, 0x50, 0x4e, 0x47]));
    await env.FILES.put("hub/1.0.0/sce_module/libc.suprx", new Uint8Array([1, 2, 3]));
  });

  it("hands out the whole file", async () => {
    const response = await SELF.fetch(URL);

    expect(response.status).toBe(200);
    expect(response.headers.get("Content-Length")).toBe("1000");
    expect(response.headers.get("Accept-Ranges")).toBe("bytes");
    expect(response.headers.get("Cache-Control")).toContain("immutable");
    expect(new Uint8Array(await response.arrayBuffer())).toEqual(BYTES);
  });

  it("resumes from a byte offset", async () => {
    const response = await SELF.fetch(URL, { headers: { Range: "bytes=400-" } });

    expect(response.status).toBe(206);
    expect(response.headers.get("Content-Range")).toBe("bytes 400-999/1000");
    expect(response.headers.get("Content-Length")).toBe("600");
    expect(new Uint8Array(await response.arrayBuffer())).toEqual(BYTES.slice(400));
  });

  it("serves a closed range and a suffix", async () => {
    const closed = await SELF.fetch(URL, { headers: { Range: "bytes=10-19" } });
    expect(closed.status).toBe(206);
    expect(closed.headers.get("Content-Range")).toBe("bytes 10-19/1000");
    expect(new Uint8Array(await closed.arrayBuffer())).toEqual(BYTES.slice(10, 20));

    const suffix = await SELF.fetch(URL, { headers: { Range: "bytes=-100" } });
    expect(suffix.status).toBe(206);
    expect(new Uint8Array(await suffix.arrayBuffer())).toEqual(BYTES.slice(900));
  });

  it("refuses a range past the end instead of sending the whole file", async () => {
    const response = await SELF.fetch(URL, { headers: { Range: "bytes=1000-" } });

    expect(response.status).toBe(416);
    expect(response.headers.get("Content-Range")).toBe("bytes */1000");
  });

  it("answers HEAD with the size only", async () => {
    const response = await SELF.fetch(URL, { method: "HEAD" });

    expect(response.status).toBe(200);
    expect(response.headers.get("Content-Length")).toBe("1000");
  });

  it("does not cache a picture, which is replaced in place", async () => {
    const response = await SELF.fetch("https://hub.example/v1/f/test-game/icon.png");

    expect(response.status).toBe(200);
    expect(response.headers.get("Content-Type")).toBe("image/png");
    expect(response.headers.get("Cache-Control")).toBe("no-cache");
  });

  it("serves the Hub's own files", async () => {
    const response = await SELF.fetch("https://hub.example/v1/f/hub/1.0.0/sce_module/libc.suprx");

    expect(response.status).toBe(200);
    expect(response.headers.get("Cache-Control")).toContain("immutable");
  });

  it("knows only the catalog's key shapes", () => {
    for (const ok of [
      KEY,
      "test-game/1.2.0/ABCD12345-0101/data/extra.txt",
      "test-game/1.2.0/ABCD12345-0100/Data Files/a+b.dat.vcdiff",
      "test-game/banner.jpg",
      "test-game/shots/6.jpg",
      "hub/1.10.0/eboot.bin",
    ]) {
      expect(isFileKey(ok), ok).toBe(true);
    }
    for (const bad of [
      "test-game/1.2.0/ABCD12345-0101/../secret",
      "test-game/1.2.0/abcd12345-0101/a",
      "test-game/1.2/ABCD12345-0101/a",
      "test-game/1.2.0/ABCD12345-0101/.hidden",
      "test-game/1.2.0/ABCD12345-0101//a",
      "test-game/shots/7.jpg",
      "test-game/icon.jpg",
      "hub/1.0.0/",
      "incoming/x",
    ]) {
      expect(isFileKey(bad), bad).toBe(false);
    }
  });

  it("404s an unknown key without touching R2", async () => {
    const response = await SELF.fetch("https://hub.example/v1/f/incoming/x");

    expect(response.status).toBe(404);
  });
});
