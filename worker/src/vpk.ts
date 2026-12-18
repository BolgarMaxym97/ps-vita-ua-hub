// GET|HEAD /v1/vpk/<slug> - the VPK of a published homebrew program (translations.kind = 'vpk'),
// from its author's server through this Worker (link.ts): the console reaches only the Hub and does
// not follow redirects. The link comes from D1, never from the request. Range goes through, so a
// broken download resumes; the app checks the size and sha256 from the catalog after the last byte.

import { proxyLink, type Upstream } from "./link";

const SLUG = /^[a-z0-9][a-z0-9-]{0,63}$/;

export async function serveVpk(request: Request, db: D1Database, slug: string, upstream: Upstream): Promise<Response> {
  if (!SLUG.test(slug)) return new Response(null, { status: 404 });
  const row = await db
    .prepare(
      `SELECT vpk_url, vpk_size FROM translations
       WHERE slug = ? AND published = 1 AND kind = 'vpk' AND link_broken_at IS NULL AND vpk_url IS NOT NULL AND vpk_size IS NOT NULL`,
    )
    .bind(slug)
    .first<{ vpk_url: string; vpk_size: number }>();
  if (!row) return new Response(null, { status: 404 });
  return proxyLink(request, row.vpk_url, row.vpk_size, upstream);
}
