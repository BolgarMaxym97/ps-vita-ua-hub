// GET /v1/catalog - every published translation with its variants and files, and the Hub's
// latest release, as the app reads it. docs/CATALOG.md describes the shape; keep it in step.
// The app fetches it over HTTPS (certificate checked), so the transport is what it trusts; the
// sha256 of every file here lets it check each download is whole before using it.

export const CATALOG_VERSION = 1;
// The first Hub release that reads this catalog shape. An older Hub that gets a newer `v` asks
// to be updated: raise it together with CATALOG_VERSION.
export const CATALOG_APP = "1.0.0";

interface TranslationRow {
  slug: string;
  title: string;
  version: string;
  released_at: string | null;
  description: string | null;
  changelog: string | null;
  authors: string | null;
  authors_url: string | null;
  text_pct: number | null;
  textures_pct: number | null;
  voice: number;
  hint: string | null;
  min_app: string | null;
  icon_sha256: string | null;
  banner_sha256: string | null;
  web_image_sha256: string | null;
  web_image_type: "jpg" | "png" | null;
  kind: "patch" | "vpk";
  vpk_url: string | null;
  vpk_size: number | null;
  vpk_sha256: string | null;
  vpk_title_id: string | null;
  updated_at: string;
}

interface ScreenshotRow {
  slug: string;
  position: number;
  sha256: string;
  caption: string | null;
}

interface VariantRow {
  id: number;
  slug: string;
  title_id: string;
  app_ver: string;
  region: string;
}

interface FileRow {
  variant_id: number;
  path: string;
  kind: "delta" | "new";
  source: "app" | "patch" | null;
  src_size: number | null;
  src_sha256: string | null;
  dst_size: number;
  dst_sha256: string;
  key: string;
  size: number;
  sha256: string;
}

interface HubRow {
  version: string;
  min_version: string | null;
  notes: string | null;
  released_at: string | null;
}

interface HubFileRow {
  version: string;
  path: string;
  size: number;
  sha256: string;
}

export async function buildCatalog(db: D1Database): Promise<string> {
  const [translations, variants, files, screenshots, installs, hubs, hubFiles, added] = await db.batch([
    db.prepare(
      `SELECT slug, title, version, released_at, description, changelog, authors, authors_url, text_pct, textures_pct,
              voice, hint, min_app, icon_sha256, banner_sha256, web_image_sha256, web_image_type, updated_at,
              kind, vpk_url, vpk_size, vpk_sha256, vpk_title_id
       FROM translations WHERE published = 1 AND link_broken_at IS NULL ORDER BY updated_at DESC, slug`,
    ),
    db.prepare(
      `SELECT v.id, v.slug, v.title_id, v.app_ver, v.region
       FROM variants v JOIN translations t ON t.slug = v.slug
       WHERE t.published = 1 ORDER BY v.slug, v.title_id, v.app_ver`,
    ),
    db.prepare(
      `SELECT f.variant_id, f.path, f.kind, f.source, f.src_size, f.src_sha256, f.dst_size, f.dst_sha256, f.key, f.size, f.sha256
       FROM variant_files f JOIN variants v ON v.id = f.variant_id JOIN translations t ON t.slug = v.slug
       WHERE t.published = 1 ORDER BY f.variant_id, f.path`,
    ),
    db.prepare(
      `SELECT s.slug, s.position, s.sha256, s.caption
       FROM screenshots s JOIN translations t ON t.slug = s.slug
       WHERE t.published = 1 ORDER BY s.slug, s.position`,
    ),
    // Popularity for sorting: consoles that installed it at least once.
    db.prepare(
      `SELECT slug, COUNT(DISTINCT install_id) AS n FROM events
       WHERE event IN ('install', 'update') AND slug IS NOT NULL GROUP BY slug`,
    ),
    db.prepare(`SELECT version, min_version, notes, released_at FROM hub_releases WHERE published = 1`),
    db.prepare(
      `SELECT f.version, f.path, f.size, f.sha256 FROM hub_files f JOIN hub_releases r ON r.version = f.version
       WHERE r.published = 1 ORDER BY f.path`,
    ),
    // When it first appeared here: released_at and updated_at move with every update.
    db.prepare("SELECT slug, MIN(at) AS at FROM catalog_events GROUP BY slug"),
  ]);

  const filesByVariant = group(files.results as unknown as FileRow[], (f) => f.variant_id);
  const variantsBySlug = group(variants.results as unknown as VariantRow[], (v) => v.slug);
  const shotsBySlug = group(screenshots.results as unknown as ScreenshotRow[], (s) => s.slug);
  const counts = new Map((installs.results as { slug: string; n: number }[]).map((r) => [r.slug, r.n]));
  const addedAt = new Map((added.results as { slug: string; at: string }[]).map((r) => [r.slug, r.at]));

  const items = (translations.results as unknown as TranslationRow[]).map((t) => ({
    slug: t.slug,
    title: t.title,
    kind: t.kind,
    // A homebrew program: a VPK on its author's server. It has no variants, so an app that cannot
    // install it yet leaves it out.
    ...(t.kind === "vpk" ? { vpk: { url: t.vpk_url, size: t.vpk_size, sha256: t.vpk_sha256, tid: t.vpk_title_id } } : {}),
    version: t.version,
    released: t.released_at,
    // for the website's "Нові" sort; the app does not use it
    added: addedAt.get(t.slug) ?? t.updated_at,
    updated: t.updated_at,
    description: t.description,
    changelog: t.changelog,
    authors: t.authors,
    authors_url: t.authors_url,
    text: t.text_pct,
    textures: t.textures_pct,
    voice: t.voice === 1,
    hint: t.hint,
    min_app: t.min_app,
    installs: counts.get(t.slug) ?? 0,
    icon: t.icon_sha256 === null ? null : { key: `${t.slug}/icon.png`, sha256: t.icon_sha256 },
    banner: t.banner_sha256 === null ? null : { key: `${t.slug}/banner.jpg`, sha256: t.banner_sha256 },
    // the website's box art; the app does not read it
    web_image:
      t.web_image_sha256 === null || t.web_image_type === null ? null : { key: `${t.slug}/web.${t.web_image_type}`, sha256: t.web_image_sha256 },
    screenshots: (shotsBySlug.get(t.slug) ?? []).map((s) => ({
      key: `${t.slug}/shots/${s.position}.jpg`,
      sha256: s.sha256,
      caption: s.caption,
    })),
    variants: (variantsBySlug.get(t.slug) ?? []).map((v) => variant(v, filesByVariant.get(v.id) ?? [])),
  }));

  return JSON.stringify({
    v: CATALOG_VERSION,
    app: CATALOG_APP,
    hub: latestHub(hubs.results as unknown as HubRow[], hubFiles.results as unknown as HubFileRow[]),
    items,
  });
}

function variant(v: VariantRow, files: FileRow[]) {
  return {
    tid: v.title_id,
    app_ver: v.app_ver,
    region: v.region,
    // Free space the install needs on ux0: every result file plus every download, all at once.
    space: files.reduce((sum, f) => sum + f.dst_size + f.size, 0),
    files: files.map((f) => ({
      path: f.path,
      kind: f.kind,
      ...(f.kind === "delta" ? { source: f.source, src: { size: f.src_size, sha256: f.src_sha256 } } : {}),
      dst: { size: f.dst_size, sha256: f.dst_sha256 },
      key: f.key,
      size: f.size,
      sha256: f.sha256,
    })),
  };
}

// The newest published release by version number (not by text: "1.10.0" is newer than "1.9.0").
function latestHub(releases: HubRow[], files: HubFileRow[]) {
  const latest = releases.reduce<HubRow | null>((best, r) => (best === null || compareVersions(r.version, best.version) > 0 ? r : best), null);
  if (latest === null) return null;
  return {
    version: latest.version,
    min_version: latest.min_version,
    notes: latest.notes,
    released: latest.released_at,
    files: files
      .filter((f) => f.version === latest.version)
      .map((f) => ({ path: f.path, key: `hub/${f.version}/${f.path}`, size: f.size, sha256: f.sha256 })),
  };
}

export function compareVersions(a: string, b: string): number {
  const pa = a.split(".").map(Number);
  const pb = b.split(".").map(Number);
  for (let i = 0; i < Math.max(pa.length, pb.length); i++) {
    const d = (pa[i] ?? 0) - (pb[i] ?? 0);
    if (d !== 0) return d;
  }
  return 0;
}

function group<T, K>(rows: T[], by: (row: T) => K): Map<K, T[]> {
  const map = new Map<K, T[]>();
  for (const row of rows) {
    const list = map.get(by(row));
    if (list) list.push(row);
    else map.set(by(row), [row]);
  }
  return map;
}

// The built catalog, kept for CATALOG_CACHE_SECONDS in this isolate: each build reads every row
// of `events` for the install counts. The Cache API stores nothing on a workers.dev address.
export interface CachedCatalog {
  body: string;
  etag: string;
  at: number;
}

let cached: CachedCatalog | null = null;

export async function cachedCatalog(env: Env): Promise<CachedCatalog> {
  const ttl = Number(env.CATALOG_CACHE_SECONDS ?? 0) * 1000;
  if (cached === null || Date.now() - cached.at >= ttl) {
    const body = await buildCatalog(env.DB);
    cached = { body, etag: `"${await sha256(body)}"`, at: Date.now() };
  }
  return cached;
}

export async function sha256(body: string): Promise<string> {
  return hex(new Uint8Array(await crypto.subtle.digest("SHA-256", new TextEncoder().encode(body))));
}

function hex(bytes: Uint8Array): string {
  return Array.from(bytes, (b) => b.toString(16).padStart(2, "0")).join("");
}
