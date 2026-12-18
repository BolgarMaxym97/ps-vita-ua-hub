// The moderator's decision on a checked submission (src/telegram.ts calls these).
// Publishing copies what the GitHub Action stored in incoming/<id>/out/ to the keys the catalog
// uses (docs/FILLING.md) - each package file to <slug>/<version>/<TID>-<APPVER>/<path>[.vcdiff] -
// and adds the rows: the translation, its variants and their files, as the manifest lists them.
// A VPK by link copies only the pictures: the translation keeps the link (translations.vpk_url).

import { outKey } from "./action";
import type { Outbound } from "./outbound";
import type { SubmissionMeta, SubmissionVariant } from "./submission-form";
import { declaredShots, removeIncoming, type Report, type SubmissionRow } from "./submissions";
import { entryName, type Manifest } from "./validate/package";

export const REJECT_REASONS = {
  piracy: "У пакеті файли гри, а не лише переклад, або це чужий переклад без дозволу автора.",
  broken: "Під час перевірки переклад не встановився або зламав гру.",
  duplicate: "Цей переклад уже є в каталозі або чекає на розгляд.",
  other: "Модератор відхилив заявку. Напишіть мені, щоб дізнатися подробиці.",
} as const;
export type RejectReason = keyof typeof REJECT_REASONS;

export type Decision = { ok: true; slug: string } | { ok: false; message: string };

export function webImageKey(slug: string, type: "jpg" | "png"): string {
  return `${slug}/web.${type}`;
}

// Where the catalog keeps a translation's screenshot (docs/FILLING.md).
export function shotKey(slug: string, position: number): string {
  return `${slug}/shots/${position}.jpg`;
}

// A package file's key: versioned, so an update never overwrites what consoles may be downloading.
export function fileKey(slug: string, version: string, entry: string): string {
  return `${slug}/${version}/${entry}`;
}

interface Copy {
  from: string;
  to: string;
  file: { size: number; sha256: string };
  type: string;
}

export async function publishSubmission(env: Env, out: Outbound, row: SubmissionRow, origin: string): Promise<Decision> {
  if (row.status !== "review") return { ok: false, message: `Заявка вже в статусі ${row.status}.` };
  const report = JSON.parse(row.report_json ?? "{}") as Report;
  const outputs = report.outputs;
  if (!outputs) return { ok: false, message: "Немає результатів перевірки." };
  const existing = await env.DB.prepare("SELECT owner_email, web_image_type FROM translations WHERE slug = ?")
    .bind(row.slug)
    .first<{ owner_email: string | null; web_image_type: "jpg" | "png" | null }>();
  if (row.kind === "new" && existing) return { ok: false, message: `Переклад ${row.slug} уже є в каталозі.` };
  // The owner from now on: whoever sent this submission.
  const ownerEmail = row.email;
  // The moderator acts on the translation as it is now: still the same owner as when the update was sent.
  if (row.kind === "update" && (!existing || ownerEmail === null || existing.owner_email !== ownerEmail)) {
    return { ok: false, message: `Переклад ${row.slug} зник або змінив власника.` };
  }
  const vpk = row.format === "vpk";
  if (vpk && (!row.vpk_url || !outputs.vpk)) return { ok: false, message: "У заявці немає перевіреного VPK." };
  const manifest: Manifest | null = vpk ? null : outputs.manifest;
  if (!vpk && !manifest) return { ok: false, message: "Немає manifest.json пакета." };

  const meta = JSON.parse(row.meta_json) as SubmissionMeta;
  const regions = new Map((JSON.parse(row.variants_json) as SubmissionVariant[]).map((v) => [`${v.tid} ${v.app_ver}`, v.region]));
  const oldKeys =
    row.kind === "update"
      ? (
          await env.DB.prepare("SELECT f.key FROM variant_files f JOIN variants v ON v.id = f.variant_id WHERE v.slug = ?").bind(row.slug).all<{ key: string }>()
        ).results.map((r) => r.key)
      : [];
  // Screenshots, when the submission brought any, replace all the old ones; an update without them
  // keeps what the translation had. The website's picture likewise.
  const shots = outputs.shots ?? [];
  const web = outputs.web ?? null;
  const captions = declaredShots(row).map((s) => s.caption);
  const oldShots =
    shots.length > 0 && row.kind === "update"
      ? (await env.DB.prepare("SELECT position FROM screenshots WHERE slug = ?").bind(row.slug).all<{ position: number }>()).results.map((r) => r.position)
      : [];

  const packageCopies: Copy[] = (manifest?.variants ?? []).flatMap((v) =>
    v.files.map((f) => {
      const entry = entryName(v, f);
      return { from: outKey(row.id, `f/${entry}`), to: fileKey(row.slug, meta.version, entry), file: f, type: "application/octet-stream" };
    }),
  );
  const copies: Copy[] = [
    ...packageCopies,
    { from: outKey(row.id, "icon.png"), to: `${row.slug}/icon.png`, file: outputs.icon, type: "image/png" },
    { from: outKey(row.id, "banner.jpg"), to: `${row.slug}/banner.jpg`, file: outputs.banner, type: "image/jpeg" },
    ...shots.map((s, i) => ({ from: outKey(row.id, `shot${i + 1}.jpg`), to: shotKey(row.slug, i + 1), file: s, type: "image/jpeg" })),
    ...(web ? [{ from: outKey(row.id, `web.${web.type}`), to: webImageKey(row.slug, web.type), file: web, type: web.type === "jpg" ? "image/jpeg" : "image/png" }] : []),
  ];
  for (const c of copies) {
    if (!(await copy(env.FILES, c.from, c.to, c.file.sha256, c.type))) return { ok: false, message: `Не вдалося скопіювати ${c.from}.` };
  }

  const today = new Date().toISOString().slice(0, 10);
  const vpkColumns = vpk ? [row.vpk_url, outputs.vpk!.size, outputs.vpk!.sha256, outputs.vpk!.tid] : [null, null, null, null];
  const translation =
    row.kind === "update"
      ? env.DB.prepare(
          `UPDATE translations SET title = ?, version = ?, released_at = ?, description = ?, changelog = ?, authors = ?,
                  authors_url = ?, text_pct = ?, textures_pct = ?, voice = ?, hint = ?, banner_sha256 = ?, icon_sha256 = ?,
                  vpk_url = ?, vpk_size = ?, vpk_sha256 = ?, vpk_title_id = ?, link_broken_at = NULL,
                  published = 1, owner_email = ?, updated_at = strftime('%Y-%m-%dT%H:%M:%SZ', 'now')
           WHERE slug = ?`,
        ).bind(
          meta.title, meta.version, today, meta.description, meta.changelog, meta.authors,
          meta.authors_url, meta.text_pct, meta.textures_pct, meta.voice ? 1 : 0, meta.hint, outputs.banner.sha256, outputs.icon.sha256,
          ...vpkColumns, ownerEmail, row.slug,
        )
      : env.DB.prepare(
          `INSERT INTO translations (slug, title, kind, version, released_at, description, changelog, authors, authors_url,
                                     text_pct, textures_pct, voice, hint, banner_sha256, icon_sha256,
                                     vpk_url, vpk_size, vpk_sha256, vpk_title_id, published, owner_email)
           VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 1, ?)`,
        ).bind(
          row.slug, meta.title, row.format, meta.version, today, meta.description, meta.changelog, meta.authors, meta.authors_url,
          meta.text_pct, meta.textures_pct, meta.voice ? 1 : 0, meta.hint, outputs.banner.sha256, outputs.icon.sha256,
          ...vpkColumns, ownerEmail,
        );

  // The update's variants replace the old ones whole: their files live under the new version's keys.
  // A variant's files go in one statement (D1 allows 50 per request on the free plan, and 100
  // parameters per statement): the rows as one JSON parameter, spread by json_each.
  const variantRows = (manifest?.variants ?? []).flatMap((v) => [
    env.DB.prepare("INSERT INTO variants (slug, title_id, app_ver, region) VALUES (?, ?, ?, ?)").bind(
      row.slug, v.tid, v.app_ver, regions.get(`${v.tid} ${v.app_ver}`) ?? v.region,
    ),
    env.DB.prepare(
      `INSERT INTO variant_files (variant_id, path, kind, source, src_size, src_sha256, dst_size, dst_sha256, key, size, sha256)
       SELECT (SELECT id FROM variants WHERE slug = ? AND title_id = ? AND app_ver = ?),
              json_extract(value, '$.path'), json_extract(value, '$.kind'), json_extract(value, '$.source'),
              json_extract(value, '$.src_size'), json_extract(value, '$.src_sha256'),
              json_extract(value, '$.dst_size'), json_extract(value, '$.dst_sha256'),
              json_extract(value, '$.key'), json_extract(value, '$.size'), json_extract(value, '$.sha256')
       FROM json_each(?)`,
    ).bind(
      row.slug, v.tid, v.app_ver,
      JSON.stringify(
        v.files.map((f) => ({
          path: f.path, kind: f.kind, source: f.source ?? null, src_size: f.src?.size ?? null, src_sha256: f.src?.sha256 ?? null,
          dst_size: f.dst.size, dst_sha256: f.dst.sha256, key: fileKey(row.slug, meta.version, entryName(v, f)), size: f.size, sha256: f.sha256,
        })),
      ),
    ),
  ]);

  await env.DB.batch([
    translation,
    ...(web ? [env.DB.prepare("UPDATE translations SET web_image_sha256 = ?, web_image_type = ? WHERE slug = ?").bind(web.sha256, web.type, row.slug)] : []),
    env.DB.prepare("DELETE FROM variant_files WHERE variant_id IN (SELECT id FROM variants WHERE slug = ?)").bind(row.slug),
    env.DB.prepare("DELETE FROM variants WHERE slug = ?").bind(row.slug),
    ...variantRows,
    ...(shots.length > 0
      ? [
          env.DB.prepare("DELETE FROM screenshots WHERE slug = ?").bind(row.slug),
          ...shots.map((s, i) =>
            env.DB.prepare("INSERT INTO screenshots (slug, position, sha256, caption) VALUES (?, ?, ?, ?)").bind(row.slug, i + 1, s.sha256, captions[i] ?? null),
          ),
        ]
      : []),
    env.DB.prepare(
      `UPDATE submissions SET status = 'published', email = NULL, updated_at = strftime('%Y-%m-%dT%H:%M:%SZ', 'now')
       WHERE id = ?`,
    ).bind(row.id),
    // Until the next hourly measure, count what moved into the catalog.
    env.DB.prepare("UPDATE storage_usage SET bytes = bytes + ? WHERE id = 1").bind(copies.reduce((n, c) => n + c.file.size, 0)),
  ]);
  await removeIncoming(env.FILES, row.id);
  // The previous version's files, now that the catalog no longer names them.
  const newKeys = new Set(packageCopies.map((c) => c.to));
  const stale = [
    ...oldKeys.filter((key) => !newKeys.has(key)),
    ...oldShots.filter((p) => p > shots.length).map((p) => shotKey(row.slug, p)),
    // a JPEG that became a PNG, or back
    ...(web && existing?.web_image_type && existing.web_image_type !== web.type ? [webImageKey(row.slug, existing.web_image_type)] : []),
  ];
  for (let i = 0; i < stale.length; i += 1000) await env.FILES.delete(stale.slice(i, i + 1000));

  if (row.email) {
    await out.sendEmail(row.email, `«${meta.title}» ${row.kind === "update" ? "оновлено" : "опубліковано"} — PS Vita UA Hub`, publishedLetter(row.id, `${origin}/t/${row.slug}`));
  }
  return { ok: true, slug: row.slug };
}

export async function rejectSubmission(env: Env, out: Outbound, row: SubmissionRow, reason: RejectReason, origin: string): Promise<Decision> {
  if (row.status !== "review") return { ok: false, message: `Заявка вже в статусі ${row.status}.` };
  await env.DB.prepare(
    `UPDATE submissions SET status = 'rejected', reject_reason = ?, email = NULL,
            updated_at = strftime('%Y-%m-%dT%H:%M:%SZ', 'now') WHERE id = ? AND status = 'review'`,
  ).bind(REJECT_REASONS[reason], row.id).run();
  await removeIncoming(env.FILES, row.id);
  if (row.email) {
    await out.sendEmail(row.email, `Заявку #${row.id} відхилено — PS Vita UA Hub`, rejectedLetter(row.id, REJECT_REASONS[reason], `${origin}/my`));
  }
  return { ok: true, slug: row.slug };
}

// R2 has no copy in the Workers binding: the bytes stream through, and R2 checks the sha256 again.
async function copy(bucket: R2Bucket, from: string, to: string, sha256: string, contentType: string): Promise<boolean> {
  const object = await bucket.get(from);
  if (!object) return false;
  const { readable, writable } = new FixedLengthStream(object.size);
  const [, put] = await Promise.all([
    object.body.pipeTo(writable),
    bucket.put(to, readable, { sha256, httpMetadata: { contentType } }),
  ]);
  return put !== null;
}

function publishedLetter(id: string, link: string): string {
  return [
    `Ваш переклад (заявка #${id}) опубліковано в каталозі PS Vita UA Hub. Дякуємо!`,
    "",
    `Сторінка перекладу: ${link}`,
    "",
    "У застосунку він з'явиться за кілька хвилин. Оновлення надсилайте з цієї ж пошти: на неї прийде код підтвердження.",
    "",
    "PS Vita UA Hub — українські переклади ігор",
  ].join("\n");
}

function rejectedLetter(id: string, reason: string, link: string): string {
  return [
    `Заявку #${id} відхилено.`,
    "",
    `Причина: ${reason}`,
    "",
    `Подробиці — у «Моїх заявках»: ${link}`,
    "Якщо не згодні або щось незрозуміло, просто відповідайте на цей лист.",
    "",
    "PS Vita UA Hub — українські переклади ігор",
  ].join("\n");
}
