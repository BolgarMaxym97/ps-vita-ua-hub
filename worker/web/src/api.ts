// GET /v1/catalog as the website reads it: the same JSON the app gets (worker/src/catalog.ts,
// docs/CATALOG.md). The site only shows it.

export interface FileRef {
  key: string;
  sha256: string;
}

export interface Variant {
  tid: string;
  app_ver: string;
  region: string;
}

export interface CatalogItem {
  slug: string;
  title: string;
  kind?: "patch" | "vpk"; // vpk: a homebrew app installed whole; older catalogs lack it (patch)
  vpk?: { url: string; size: number; sha256: string; tid: string }; // kind vpk only
  version: string;
  released: string | null;
  added?: string; // when it first appeared in the catalog; older catalogs lack it
  updated: string;
  description: string | null;
  changelog: string | null;
  authors: string | null;
  authors_url: string | null;
  text: number | null;
  textures: number | null;
  voice: boolean;
  hint: string | null;
  installs: number;
  banner: FileRef | null;
  icon: FileRef | null;
  web_image: FileRef | null; // box art for the website
  screenshots: (FileRef & { caption: string | null })[];
  variants: Variant[];
}

export const byTitle = new Intl.Collator("uk", { sensitivity: "base", numeric: true });

export async function fetchCatalog(api: string, signal?: AbortSignal): Promise<CatalogItem[]> {
  const response = await fetch(`${api}/catalog`, { signal });
  if (!response.ok) throw new Error(`CATALOG_HTTP_${response.status}`);
  const body = (await response.json()) as { items: CatalogItem[] };
  // Alphabetical by title: what a visitor looks a game up by.
  return [...body.items].sort((a, b) => byTitle.compare(a.title, b.title));
}

// The sha256 in the query only busts the browser cache when the picture changes;
// the Worker ignores it.
export function fileUrl(api: string, file: FileRef): string {
  return `${api}/f/${file.key}?v=${file.sha256.slice(0, 12)}`;
}

// Regions in the order the app lists them. ALL: a homebrew VPK, which has no variants and runs on any console.
export const ANY_REGION = "ALL";
const REGION_ORDER = [ANY_REGION, "EU", "US", "JP", "ASIA"];
const REGION_LABELS: Record<string, string> = { ALL: "Усі регіони", EU: "Європа", US: "США", JP: "Японія", ASIA: "Азія" };

export function regionLabel(region: string): string {
  return REGION_LABELS[region] ?? region;
}

export function regionsOf(item: CatalogItem): string[] {
  if (item.kind === "vpk") return [ANY_REGION];
  const regions = new Set(item.variants.map((v) => v.region));
  return REGION_ORDER.filter((r) => regions.has(r));
}

export function formatDate(iso: string | null): string {
  if (!iso) return "";
  const [date] = iso.split(/[T ]/);
  const [y, m, d] = date.split("-");
  return d && m && y ? `${d}.${m}.${y}` : iso;
}
