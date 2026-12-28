import { byTitle, regionLabel } from "./api";

// The list of games in the article /games-in-ukrainian, the same for the page (pages/Games.tsx) and
// for the HTML the Worker serves (worker/src/seo.ts).
export const GAMES_PATH = "/games-in-ukrainian";
export const GAMES_TITLE = "Українізатори для PS Vita: список ігор українською і як встановити";

interface Listed {
  slug: string;
  title: string;
  kind?: "patch" | "vpk";
  voice: boolean;
  authors: string | null;
  text: number | null;
  variants: { region: string }[];
}

export interface GameRow {
  slug: string;
  title: string;
  note: string; // under the title: who made it, whether it is voiced or a program of its own
  text: string;
  regions: string;
}

// By title. A VPK has no variants: it runs on any console.
export function gameRows(items: Listed[]): GameRow[] {
  return [...items]
    .sort((a, b) => byTitle.compare(a.title, b.title))
    .map((i) => ({
      slug: i.slug,
      title: i.title,
      note: [i.authors, i.voice ? "з озвученням" : null, i.kind === "vpk" ? "окрема програма" : null].filter(Boolean).join(" · "),
      text: i.text === null ? "—" : `${i.text}%`,
      regions: i.kind === "vpk" ? "будь-який" : [...new Set(i.variants.map((v) => regionLabel(v.region)))].join(", "),
    }));
}
