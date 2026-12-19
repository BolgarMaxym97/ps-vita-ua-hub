import { SELF } from "cloudflare:test";
import { beforeEach, describe, expect, it } from "vitest";
import { latestVpkUrl, REPO, resetDownloadCache, serveLatestVpk, versionFromLocation } from "../src/download";

// GitHub answers /releases/latest with a redirect to the release's tag page.
function github(location: string | null, calls: string[] = []): typeof fetch {
  return (async (input: RequestInfo | URL) => {
    calls.push(String(input));
    return new Response(null, { status: 302, headers: location ? { Location: location } : {} });
  }) as typeof fetch;
}

describe("latest VPK", () => {
  beforeEach(() => resetDownloadCache());

  it("reads the version from the tag the redirect names", () => {
    expect(versionFromLocation(`${REPO}/releases/tag/v1.2.1`)).toBe("1.2.1");
    expect(versionFromLocation(`${REPO}/releases`)).toBeNull();
    expect(versionFromLocation(null)).toBeNull();
  });

  it("points at UAHub.vpk in the release", async () => {
    expect(await latestVpkUrl(github(`${REPO}/releases/tag/v1.2.1`))).toBe(`${REPO}/releases/download/v1.2.1/UAHub.vpk`);
  });

  it("asks GitHub once an hour, not per download", async () => {
    const calls: string[] = [];
    const fetcher = github(`${REPO}/releases/tag/v1.2.1`, calls);
    await latestVpkUrl(fetcher, 0);
    await latestVpkUrl(fetcher, 30 * 60 * 1000);
    expect(calls).toHaveLength(1);
    await latestVpkUrl(fetcher, 61 * 60 * 1000);
    expect(calls).toHaveLength(2);
  });

  it("keeps the last known VPK when GitHub does not answer as expected", async () => {
    await latestVpkUrl(github(`${REPO}/releases/tag/v1.2.1`), 0);
    expect(await latestVpkUrl(github(null), 2 * 60 * 60 * 1000)).toBe(`${REPO}/releases/download/v1.2.1/UAHub.vpk`);
  });

  it("sends people to the release page when nothing is known", async () => {
    const failing = (async () => {
      throw new Error("offline");
    }) as unknown as typeof fetch;
    const response = await serveLatestVpk(failing);
    expect(response.status).toBe(302);
    expect(response.headers.get("Location")).toBe(`${REPO}/releases/latest`);
  });

  it("sends the file itself over plain http, for VitaShell's QR download", async () => {
    const calls: string[] = [];
    const fetcher = (async (input: RequestInfo | URL) => {
      calls.push(String(input));
      if (String(input).endsWith("/releases/latest")) return new Response(null, { status: 302, headers: { Location: `${REPO}/releases/tag/v1.2.1` } });
      return new Response("VPKBYTES", { headers: { "Content-Length": "8" } });
    }) as typeof fetch;
    const response = await serveLatestVpk(fetcher, new Request("http://hub.example/dl/UAHub.vpk"));
    expect(response.status).toBe(200);
    expect(response.headers.get("Content-Disposition")).toBe("attachment; filename=UAHub.vpk");
    expect(response.headers.get("Content-Length")).toBe("8");
    expect(await response.text()).toBe("VPKBYTES");
    expect(calls[1]).toBe(`${REPO}/releases/download/v1.2.1/UAHub.vpk`);

    const head = await serveLatestVpk(fetcher, new Request("http://hub.example/dl/UAHub.vpk", { method: "HEAD" }));
    expect(head.status).toBe(200);
    expect(head.body).toBeNull();

    const https = await serveLatestVpk(fetcher, new Request("https://hub.example/dl/UAHub.vpk"));
    expect(https.status).toBe(302);
  });

  it("answers only GET and HEAD at /dl/UAHub.vpk", async () => {
    const response = await SELF.fetch("https://hub.example/dl/UAHub.vpk", { method: "POST" });
    expect(response.status).toBe(405);
  });
});
