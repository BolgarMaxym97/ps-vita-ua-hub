import { SELF } from "cloudflare:test";
import { env } from "cloudflare:workers";
import { beforeEach, describe, expect, it } from "vitest";

const URL = "https://hub.example/v1/event";

function post(body: unknown) {
  return SELF.fetch(URL, { method: "POST", body: typeof body === "string" ? body : JSON.stringify(body) });
}

describe("POST /v1/event", () => {
  beforeEach(async () => {
    await env.DB.exec("DELETE FROM events;");
  });

  it("stores an install report", async () => {
    const response = await post({
      v: 1, id: "7KQ2M9XA", event: "install", app: "1.0.0", model: "PCH-2000", fw: "3.65",
      slug: "test-game", tv: "1.2.0", tid: "ABCD12345", app_ver: "01.01", ms: 61234,
    });

    expect(response.status).toBe(204);
    const row = await env.DB.prepare("SELECT * FROM events").first();
    expect(row).toMatchObject({
      install_id: "7KQ2M9XA", event: "install", app_version: "1.0.0", model: "PCH-2000", system_version: "3.65",
      slug: "test-game", translation_version: "1.2.0", title_id: "ABCD12345", app_ver: "01.01", duration_ms: 61234,
    });
  });

  it("stores an error with its stage and code", async () => {
    const response = await post({ v: 1, id: "7KQ2M9XA", event: "error", app: "1.0.0", stage: "apply", code: "SRC_SHA" });

    expect(response.status).toBe(204);
    expect(await env.DB.prepare("SELECT error_stage, error_code FROM events").first()).toEqual({ error_stage: "apply", error_code: "SRC_SHA" });
  });

  it("refuses what the app would never send", async () => {
    const good = { v: 1, id: "7KQ2M9XA", event: "install", app: "1.0.0" };
    for (const bad of [
      { ...good, v: 2 },
      { ...good, id: "7KQ2M9XI" },
      { ...good, event: "hack" },
      { ...good, app: "" },
      { ...good, tid: "0004000000053F00" },
      { ...good, app_ver: "1.01" },
      { ...good, ms: "12" },
      { ...good, log: "x".repeat(2049) },
    ]) {
      expect((await post(bad)).status, JSON.stringify(bad)).toBe(400);
    }
    expect((await post("{")).status).toBe(400);
    expect(await env.DB.prepare("SELECT COUNT(*) AS n FROM events").first("n")).toBe(0);
  });

  it("refuses a body too big to be a report", async () => {
    expect((await post("x".repeat(5000))).status).toBe(413);
  });

  it("allows only POST", async () => {
    expect((await SELF.fetch(URL)).status).toBe(405);
  });
});

describe("GET /v1/health", () => {
  it("answers ok", async () => {
    expect(await (await SELF.fetch("https://hub.example/v1/health")).text()).toBe("ok");
  });
});
