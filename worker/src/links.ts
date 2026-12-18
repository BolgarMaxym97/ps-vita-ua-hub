// The daily check of VPK links (translations.vpk_url): the hourly Cron tries the links not tried for a
// day, a few at a time. One that stopped working - no answer, a page instead of the file, another
// size - leaves the catalog (link_broken_at) and the moderator hears of it; one that works again
// comes back. A file swapped for another of the same size is not seen here: the app refuses it by its
// sha256 (GET /v1/vpk, vpk.ts) and installs nothing.

import { probeLink } from "./link";
import type { Outbound } from "./outbound";

export const LINKS_PER_RUN = 20;
const DAY_MS = 24 * 60 * 60 * 1000;

interface LinkRow {
  slug: string;
  title: string;
  vpk_url: string;
  vpk_size: number;
  link_broken_at: string | null;
}

export async function checkLinks(env: Env, out: Outbound, now = new Date()): Promise<void> {
  const stamp = iso(now);
  const { results } = await env.DB.prepare(
    `SELECT slug, title, vpk_url, vpk_size, link_broken_at FROM translations
     WHERE vpk_url IS NOT NULL AND published = 1 AND (link_checked_at IS NULL OR link_checked_at < ?)
     ORDER BY link_checked_at IS NOT NULL, link_checked_at LIMIT ?`,
  ).bind(iso(new Date(now.getTime() - DAY_MS)), LINKS_PER_RUN).all<LinkRow>();

  for (const row of results) {
    const probe = await probeLink(row.vpk_url, row.vpk_size, out.link);
    const problem = "problem" in probe ? probe.problem : null;
    await env.DB.prepare(
      // a link already broken keeps the time it broke
      "UPDATE translations SET link_checked_at = ?, link_broken_at = CASE WHEN ? THEN COALESCE(link_broken_at, ?) ELSE NULL END WHERE slug = ?",
    ).bind(stamp, problem ? 1 : 0, stamp, row.slug).run();

    const was = row.link_broken_at !== null;
    if (problem && !was) await tell(env, out, `🔗 Посилання на VPK не працює (${problem}), програму прибрано з каталогу: <b>${escape(row.title)}</b> · <code>${row.slug}</code>\n${escape(row.vpk_url)}`);
    if (!problem && was) await tell(env, out, `✅ Посилання на VPK знову працює, програма повернулася в каталог: <b>${escape(row.title)}</b> · <code>${row.slug}</code>`);
  }
}

async function tell(env: Env, out: Outbound, text: string): Promise<void> {
  if (!env.TG_BOT_TOKEN || !env.ADMIN_TG_ID) return;
  await out.telegram("sendMessage", { chat_id: env.ADMIN_TG_ID, text, parse_mode: "HTML", link_preview_options: { is_disabled: true } });
}

function iso(date: Date): string {
  return date.toISOString().replace(/\.\d{3}Z$/, "Z");
}

function escape(text: string): string {
  return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
}
