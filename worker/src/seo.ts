// The website's pages as search engines and link previews (Telegram, Discord, ...) see them.
// The site is a React SPA: its index.html has an empty <div id="root"> and one title for every page.
// Each page request is answered here instead: the same index.html with that page's title,
// description, canonical address and Open Graph tags, and its text (headings, the list of
// translations, a translation's description) inside #root for crawlers that do not run JS.
// React replaces #root's content when it starts, so visitors see the usual page.
// /sitemap.xml lists the pages worth indexing. Both read the in-memory catalog (catalog.ts), so a
// page view costs no D1 reads beyond what /v1/catalog already does.

import { GAMES_PATH, GAMES_TITLE, gameRows } from "../web/src/games";
import { others } from "../web/src/others";
import { cachedCatalog } from "./catalog";

const SITE = "PS Vita UA Hub";

interface Item {
  slug: string;
  title: string;
  kind: "patch" | "vpk";
  voice: boolean;
  version: string;
  updated: string;
  description: string | null;
  changelog: string | null;
  authors: string | null;
  text: number | null;
  textures: number | null;
  banner: { key: string; sha256: string } | null;
  web_image: { key: string; sha256: string } | null;
  variants: { region: string; tid: string; app_ver: string }[];
}

// web/public/og.jpg, 1200 x 630
const OG_IMAGE = "/og.jpg";

interface Page {
  status: number;
  title: string;
  description: string;
  path: string; // canonical
  index: boolean;
  image?: string; // path of a picture for link previews; without one, OG_IMAGE
  body: string; // HTML for #root
  jsonLd?: (origin: string) => object;
}

// The routes worker/web/src/App.tsx knows; wrangler.jsonc "run_worker_first" sends them here.
const PAGES = new Set(["/", "/install", GAMES_PATH, "/translators", "/mcp", "/api-docs", "/upload", "/support", "/my", "/feedback"]);

export function isPage(pathname: string): boolean {
  return (
    PAGES.has(pathname.replace(/(.)\/+$/, "$1")) ||
    pathname.startsWith("/t/") ||
    pathname.startsWith("/submission/")
  );
}

// The site moved from workers.dev to SITE_URL. Only its pages: the API, files, feeds and downloads
// never come here and answer at both addresses. A visitor's submissions stay where they were made:
// the cookie that opens them belongs to that address.
function isMoved(url: URL, path: string, env: Env): boolean {
  return Boolean(env.MOVED_STATUS) && url.hostname.endsWith(".workers.dev") && path !== "/my" && !path.startsWith("/submission/");
}

// A page of instructions in full, as the build rendered it (web/prerender.ts); null for the others.
const PRERENDERED = new Set(["/install", GAMES_PATH, "/translators", "/mcp", "/api-docs"]);

async function prerendered(path: string, env: Env): Promise<string | null> {
  if (!PRERENDERED.has(path)) return null;
  try {
    const response = await env.ASSETS.fetch(new Request(`${env.SITE_URL}/prerendered.json`));
    return ((await response.json()) as Record<string, string>)[path] ?? null;
  } catch {
    return null; // the short text describe() gives
  }
}

export async function servePage(request: Request, env: Env): Promise<Response> {
  const url = new URL(request.url);
  // One address per page: a trailing slash moves to the canonical one.
  const to = url.pathname.replace(/\/+$/, "") || "/";
  if (isMoved(url, to, env)) return Response.redirect(`${env.SITE_URL}${to}${url.search}`, Number(env.MOVED_STATUS));
  if (to !== url.pathname) return Response.redirect(`${url.origin}${to}${url.search}`, 301);

  const shell = await env.ASSETS.fetch(new Request(`${url.origin}/`));
  if (!shell.ok) return shell;
  let list: Item[];
  try {
    list = await items(env);
  } catch {
    return shell; // D1 down: the plain SPA still loads and shows its own error
  }
  const page = describe(url.pathname, list);
  const body = (await prerendered(url.pathname, env))?.replace("{{games}}", () => gamesTable(list)) ?? page.body;
  const origin = env.SITE_URL; // not the request's own address: the site answers at two

  const head = [
    `<link rel="canonical" href="${esc(origin + page.path)}">`,
    page.index ? "" : `<meta name="robots" content="noindex">`,
    `<meta property="og:site_name" content="${SITE}">`,
    `<meta property="og:locale" content="uk_UA">`,
    `<meta property="og:type" content="website">`,
    `<meta property="og:title" content="${esc(page.title)}">`,
    `<meta property="og:description" content="${esc(page.description)}">`,
    `<meta property="og:url" content="${esc(origin + page.path)}">`,
    `<meta property="og:image" content="${esc(origin + (page.image ?? OG_IMAGE))}">`,
    page.image ? "" : `<meta property="og:image:width" content="1200">\n    <meta property="og:image:height" content="630">`,
    `<meta name="twitter:card" content="summary_large_image">`,
    page.jsonLd ? `<script type="application/ld+json">${JSON.stringify(page.jsonLd(origin)).replace(/</g, "\\u003c")}</script>` : "",
  ].filter(Boolean).join("\n    ");

  const rewritten = new HTMLRewriter()
    .on("title", { element: (e) => void e.setInnerContent(page.title) })
    .on('meta[name="description"]', { element: (e) => void e.setAttribute("content", page.description) })
    .on("head", { element: (e) => void e.append(head, { html: true }) })
    .on("#root", { element: (e) => void e.setInnerContent(body, { html: true }) })
    .transform(shell);

  return new Response(request.method === "HEAD" ? null : rewritten.body, {
    status: page.status,
    headers: { "Content-Type": "text/html; charset=utf-8", "Cache-Control": "no-cache" },
  });
}

// Served here rather than as a file: the Sitemap line must be a full address, and the site's comes
// from SITE_URL, not from the request.
// Allowed under /v1/: what the pages load as they open. Googlebot runs the SPA, which replaces the
// HTML above, and a forbidden request leaves an error message as the page's text.
export function robots(request: Request, env: Env): Response {
  const body = `User-agent: *
Allow: /v1/catalog
Allow: /v1/f/
Allow: /v1/upload/status
Allow: /v1/feedback
Disallow: /v1/
Disallow: /dl/
Disallow: /my
Disallow: /submission/

Sitemap: ${env.SITE_URL}/sitemap.xml
`;
  return new Response(request.method === "HEAD" ? null : body, {
    headers: { "Content-Type": "text/plain; charset=utf-8", "Cache-Control": "public, max-age=3600" },
  });
}

export async function sitemap(request: Request, env: Env): Promise<Response> {
  const origin = env.SITE_URL;
  const list = await items(env);
  const newest = list.map((i) => i.updated.slice(0, 10)).sort().at(-1);
  const urls: [string, string | undefined][] = [
    ["/", newest],
    ["/install", undefined],
    [GAMES_PATH, newest],
    ["/translators", undefined],
    ["/mcp", undefined],
    ["/api-docs", undefined],
    ["/upload", undefined],
    ["/support", undefined],
    ["/feedback", undefined],
    ...list.map((i): [string, string] => [`/t/${i.slug}`, i.updated.slice(0, 10)]),
  ];
  const body = `<?xml version="1.0" encoding="UTF-8"?>
<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">
${urls.map(([path, lastmod]) => `  <url><loc>${esc(origin + path)}</loc>${lastmod ? `<lastmod>${esc(lastmod)}</lastmod>` : ""}</url>`).join("\n")}
</urlset>
`;
  return new Response(request.method === "HEAD" ? null : body, {
    headers: { "Content-Type": "application/xml; charset=utf-8", "Cache-Control": "no-cache" },
  });
}

async function items(env: Env): Promise<Item[]> {
  const { body } = await cachedCatalog(env);
  const list = (JSON.parse(body) as { items: Item[] }).items;
  const byTitle = new Intl.Collator("uk", { sensitivity: "base", numeric: true });
  return [...list].sort((a, b) => byTitle.compare(a.title, b.title));
}

function describe(path: string, list: Item[]): Page {
  if (path === "/") return catalogPage(list);

  const translation = /^\/t\/([a-z0-9-]+)$/.exec(path);
  if (translation) {
    const item = list.find((i) => i.slug === translation[1]);
    return item ? translationPage(item, others(list, item.slug)) : notFound(path);
  }

  switch (path) {
    case "/install":
      return simple(path, "Як встановити PS Vita UA Hub на PS Vita",
        "Покрокова інструкція: встановлення застосунку PS Vita UA Hub на PS Vita з HENkaku через VitaShell, відповіді на часті питання.",
        "Як встановити PS Vita UA Hub",
        "Завантажте UAHub.vpk, скопіюйте його на консоль через VitaShell (FTP або USB) і встановіть. Потрібні HENkaku і VitaShell.");
    case GAMES_PATH:
      return gamesPage(list);
    case "/translators":
      return simple(path, "Як зробити український переклад гри для PS Vita — для перекладачів",
        "Як додати або оновити переклад гри для PS Vita з теки rePatch, ZIP чи готового пакета UA Hub. Збереження чернетки, поширені помилки та скіли для ШІ-агентів.",
        "Перекладачам",
        "Покрокова інструкція, як додати переклад гри для PS Vita в каталог, і скіли для ШІ-агентів, які допомагають перекласти гру українською.");
    case "/mcp":
      return simple(path, `MCP для ШІ-агентів: надіслати переклад у ${SITE}`,
        "Безкоштовний MCP-сервер PS Vita UA Hub: Claude чи інший ШІ-агент сам збере й перевірить пакет з українським перекладом гри для PS Vita і надішле заявку в каталог.",
        "MCP для ШІ-агентів",
        "MCP-сервер працює на вашому комп'ютері. Агент збирає пакет з теки rePatch, перевіряє його за правилами сайту й надсилає заявку, коли ви підтвердите її кодом з листа.");
    case "/api-docs":
      return simple(path, "API для сайтів і ботів: українські переклади ігор для PS Vita",
        "RSS і JSON з новими перекладами без токена, доступ до каталогу з файлами за токеном. Як отримати токен і правила.",
        "API для сайтів і ботів",
        "Нові переклади віддають /feed/ (RSS) і /api/v1/updates (JSON) без токена. Доступ до каталогу з файлами — за токеном: щоб його отримати, напишіть автору сайту.");
    case "/upload":
      return simple(path, "Додати свій український переклад гри для PS Vita",
        "Додайте свій український переклад гри для PS Vita: виберіть теку rePatch і теку гри, сайт сам підготує й перевірить файли, після модерації переклад з'явиться в PS Vita UA Hub.",
        "Додати переклад",
        "Виберіть теку rePatch з перекладом і теку розшифрованої гри. Сайт сам знайде змінені файли, перевірить їх, а після модерації переклад з'явиться в каталозі.");
    case "/support":
      return simple(path, `Підтримати проєкт — ${SITE}`,
        "Підтримайте PS Vita UA Hub і українські переклади ігор для PS Vita донатом на банку monobank.",
        "Підтримати проєкт",
        "PS Vita UA Hub безкоштовний. Донат на банку monobank допомагає перекладати нові ігри й тримати сервіс.");
    case "/feedback":
      return simple(path, `Повідомити про проблему — ${SITE}`,
        "Знайшли помилку в застосунку PS Vita UA Hub, на сайті чи в українському перекладі гри? Опишіть її й додайте скріншоти: заявка піде розробнику та автору перекладу.",
        "Повідомити про проблему",
        "Оберіть, чого стосується проблема, опишіть її й додайте скріншоти.");
    case "/my":
      return { ...simple(path, `Мої заявки — ${SITE}`, "Заявки на додавання перекладів, надіслані з цього браузера.", "Мої заявки", ""), index: false };
  }
  if (/^\/submission\/[0-9a-f]{16}$/.test(path)) {
    return { ...simple(path, `Заявка — ${SITE}`, "Статус заявки на додавання перекладу.", "Заявка", ""), index: false };
  }
  return notFound(path);
}

function catalogPage(list: Item[]): Page {
  const title = `Українізатори ігор для PS Vita — українські переклади | ${SITE}`;
  const description =
    `Каталог українських перекладів (українізаторів) ігор для PS Vita: ${list.length} ${plural(list.length)}. ` +
    "Встановлення однією кнопкою через застосунок PS Vita UA Hub прямо на консолі.";
  const rows = list.map((i) =>
    `<li><a href="/t/${esc(i.slug)}">${esc(i.title)}</a> — українською, версія ${esc(i.version)}${i.authors ? `, переклад: ${esc(i.authors)}` : ""}</li>`,
  );
  return {
    status: 200,
    title,
    description,
    path: "/",
    index: true,
    body: `<main class="page"><h1>Українізатори й українські переклади ігор для PS Vita</h1>
<p>${esc(description)}</p>
<p><a href="/install">Як встановити PS Vita UA Hub</a> · <a href="${GAMES_PATH}">Ігри українською: список і поради</a> · <a href="/upload">Додати свій переклад</a> · <a href="/translators">Перекладачам</a> · <a href="/mcp">MCP</a> · <a href="/api-docs">API</a></p>
<ul>${rows.join("")}</ul></main>`,
    // Google takes the site's name in search results from here; url is required
    jsonLd: (origin) => ({ "@context": "https://schema.org", "@type": "WebSite", name: SITE, url: `${origin}/`, inLanguage: "uk" }),
  };
}

// The article's text comes from the build (web/src/pages/Games.tsx), the list from the catalog.
function gamesPage(list: Item[]): Page {
  const description = `Повний список українізаторів ігор для PS Vita: ${gameRows(list).length} ${plural(gameRows(list).length)}, автори, регіони. Що потрібно для встановлення і відповіді на часті питання.`;
  return {
    ...simple(GAMES_PATH, GAMES_TITLE, description, GAMES_TITLE, ""),
    jsonLd: (origin) => ({
      "@context": "https://schema.org",
      "@graph": [
        {
          "@type": "Article",
          headline: GAMES_TITLE,
          description,
          url: origin + GAMES_PATH,
          image: origin + OG_IMAGE,
          inLanguage: "uk",
          datePublished: "2026-12-27",
          dateModified: ["2026-12-27", ...list.map((i) => i.updated.slice(0, 10))].sort().at(-1),
          author: { "@type": "Person", name: "Max Bolhar", url: "https://github.com/BolgarMaxym97" },
        },
        {
          "@type": "BreadcrumbList",
          itemListElement: [
            { "@type": "ListItem", position: 1, name: "Українські переклади", item: `${origin}/` },
            { "@type": "ListItem", position: 2, name: "Ігри українською", item: origin + GAMES_PATH },
          ],
        },
      ],
    }),
  };
}

// As GamesTable in web/src/pages/Games.tsx.
function gamesTable(list: Item[]): string {
  const rows = gameRows(list);
  return `<p>Зараз у каталозі ${rows.length} ${plural(rows.length)}. Натисніть на назву, щоб побачити опис, скріншоти й зміни.</p>
<table class="games"><thead><tr><th scope="col">Гра</th><th scope="col">Текст</th><th scope="col">Регіон</th></tr></thead>
<tbody>${rows.map((r) => `<tr><td><a href="/t/${esc(r.slug)}">${esc(r.title)}</a>${r.note ? `<div class="small muted">${esc(r.note)}</div>` : ""}</td><td>${r.text}</td><td>${esc(r.regions)}</td></tr>`).join("\n")}</tbody></table>`;
}

function translationPage(item: Item, more: Item[]): Page {
  const title = `${item.title} українською — переклад для PS Vita`;
  const regions = [...new Set(item.variants.map((v) => v.tid))].join(", ");
  const facts = [
    `Версія ${item.version}`,
    item.authors ? `переклад: ${item.authors}` : "",
    regions ? `Title ID: ${regions}` : "",
    item.text === null ? "" : `текст ${item.text}%`,
    item.textures === null ? "" : `текстури ${item.textures}%`,
  ].filter(Boolean).join(", ");
  const description = clip(
    `Український переклад ${item.title} для PS Vita. ${item.description ? oneLine(item.description) : facts + "."}`,
    160,
  );
  const picture = item.web_image ?? item.banner;
  // the lines Translation.tsx shows
  const changes = (item.changelog ?? "").split("\n").map((line) => line.replace(/^[-*•]\s*/, "").trim()).filter(Boolean);
  return {
    status: 200,
    title,
    description,
    path: `/t/${item.slug}`,
    index: true,
    image: picture ? `/v1/f/${picture.key}` : undefined,
    body: `<main class="page"><p><a href="/">← Усі переклади</a></p>
<h1>${esc(item.title)} — український переклад</h1>
<p>${esc(facts)}.</p>
${item.description ? `<p>${esc(item.description)}</p>` : ""}
${changes.length ? `<h2>Що нового у ${esc(item.version)}</h2><ul>${changes.map((line) => `<li>${esc(line)}</li>`).join("")}</ul>` : ""}
<p>Встановлюється однією кнопкою через застосунок <a href="/install">PS Vita UA Hub</a> на PS Vita з HENkaku.</p>
<h2>Інші переклади для PS Vita</h2>
<ul>${more.map((i) => `<li><a href="/t/${esc(i.slug)}">${esc(i.title)}</a></li>`).join("")}</ul></main>`,
    jsonLd: (origin) => ({
      "@context": "https://schema.org",
      "@graph": [
        {
          "@type": "CreativeWork",
          name: `${item.title} — український переклад`,
          description,
          url: `${origin}/t/${item.slug}`,
          inLanguage: "uk",
          version: item.version,
          dateModified: item.updated,
          isAccessibleForFree: true,
          about: { "@type": "VideoGame", name: item.title, gamePlatform: "PS Vita" },
          ...(item.authors ? { creditText: item.authors } : {}),
          ...(picture ? { image: `${origin}/v1/f/${picture.key}` } : {}),
        },
        {
          "@type": "BreadcrumbList",
          itemListElement: [
            { "@type": "ListItem", position: 1, name: "Українські переклади", item: `${origin}/` },
            { "@type": "ListItem", position: 2, name: item.title, item: `${origin}/t/${item.slug}` },
          ],
        },
      ],
    }),
  };
}

function simple(path: string, title: string, description: string, heading: string, text: string): Page {
  return {
    status: 200,
    title,
    description,
    path,
    index: true,
    body: `<main class="page"><h1>${esc(heading)}</h1>${text ? `<p>${esc(text)}</p>` : ""}<p><a href="/">Каталог перекладів</a></p></main>`,
  };
}

function notFound(path: string): Page {
  return {
    ...simple(path, `Сторінку не знайдено — ${SITE}`, "Такої сторінки немає.", "Сторінку не знайдено", ""),
    status: 404,
    index: false,
  };
}

function plural(n: number): string {
  const tens = n % 100, ones = n % 10;
  if (tens >= 11 && tens <= 14) return "перекладів";
  if (ones === 1) return "переклад";
  if (ones >= 2 && ones <= 4) return "переклади";
  return "перекладів";
}

export function oneLine(text: string): string {
  return text.replace(/\s+/g, " ").trim();
}

export function clip(text: string, max: number): string {
  if (text.length <= max) return text;
  const cut = text.slice(0, max - 1);
  return `${cut.slice(0, cut.lastIndexOf(" ") > max / 2 ? cut.lastIndexOf(" ") : cut.length)}…`;
}

export function esc(text: string): string {
  return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");
}
