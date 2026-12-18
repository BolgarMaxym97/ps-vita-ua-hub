// GET|HEAD /dl/UAHub.vpk - the app's VPK from the latest GitHub release, for the website's
// download button. Releases carry it as UAHub.vpk (tools/make-hub-release.py), so GitHub's own
// /releases/latest/download/UAHub.vpk would do - but it is a redirect to a redirect that some
// download managers and older browsers drop, so this address resolves the tag once an hour and
// sends one redirect to the file.
//
// The tag comes from where github.com/<repo>/releases/latest redirects to, not from the REST API:
// the API allows 60 unauthenticated requests an hour per IP, and Workers share their IPs.

export const REPO = "https://github.com/BolgarMaxym97/ps-vita-ua-hub";
export const VPK_NAME = "UAHub.vpk";
const CACHE_MS = 60 * 60 * 1000;

let cached: { url: string; at: number } | null = null;

export function resetDownloadCache(): void {
  cached = null;
}

// The release page a /releases/latest redirect names: ".../releases/tag/v1.2.1" -> "1.2.1".
export function versionFromLocation(location: string | null): string | null {
  const match = /\/releases\/tag\/v(\d+\.\d+\.\d+)\/?$/.exec(location ?? "");
  return match ? match[1] : null;
}

export function vpkUrl(version: string): string {
  return `${REPO}/releases/download/v${version}/${VPK_NAME}`;
}

export async function latestVpkUrl(fetcher: typeof fetch = fetch, now = Date.now()): Promise<string | null> {
  if (cached && now - cached.at < CACHE_MS) return cached.url;
  const response = await fetcher(`${REPO}/releases/latest`, {
    method: "HEAD",
    redirect: "manual",
    headers: { "User-Agent": "psvita-ua-hub-worker" },
  });
  const version = versionFromLocation(response.headers.get("Location"));
  if (version === null) return cached?.url ?? null; // GitHub hiccup: an older answer beats none
  cached = { url: vpkUrl(version), at: now };
  return cached.url;
}

export async function serveLatestVpk(fetcher: typeof fetch = fetch): Promise<Response> {
  let url: string | null = null;
  try {
    url = await latestVpkUrl(fetcher);
  } catch {
    url = cached?.url ?? null;
  }
  // Without a version, the release page still lets a person download it by hand.
  return new Response(null, {
    status: 302,
    headers: { Location: url ?? `${REPO}/releases/latest`, "Cache-Control": "no-store" },
  });
}
