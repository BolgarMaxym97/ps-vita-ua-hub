# Розгортання Worker (вручну, один раз)

Worker `psvita-ua-hub` віддає каталог і файли та приймає статистику. Він повністю окремий від
3DS UA Hub: свої D1 і R2. Код лежить у `worker/`, усі команди запускаються звідти.

## Розробка

```bash
npm install
npm test                 # Vitest у рантаймі Workers, локальні D1 і R2
npm run typecheck
npx wrangler d1 migrations apply psvita-ua-hub --local    # один раз перед `npm run dev`
npm run dev              # http://localhost:8787
```

Перекладати в локальну базу можна тими самими файлами, що й у прод (див. [FILLING.md](FILLING.md)).
Для цього в командах `wrangler` пиши `--local` замість `--remote`.

## Перше розгортання

```bash
npx wrangler login

npx wrangler d1 create psvita-ua-hub
```

Команда друкує `database_id`. Встав його у `wrangler.jsonc` замість нулів. Якщо Wrangler
запропонує додати базу сам, відповідай «no»: зв'язка вже прописана.

```bash
npx wrangler r2 bucket create psvita-ua-hub-files
npx wrangler d1 migrations apply psvita-ua-hub --remote     # очікуй 0001_catalog.sql ✅, 0002_events.sql ✅

```bash
npx wrangler deploy                                         # друкує https://psvita-ua-hub.<акаунт>.workers.dev
curl https://psvita-ua-hub.<акаунт>.workers.dev/v1/health   # очікуй: ok
curl -s https://psvita-ua-hub.<акаунт>.workers.dev/v1/catalog | head -c 200
```

Базова адреса Worker живе в застосунку однією константою. Коли домен зміниться, міняється лише вона.

## Прод (розгорнуто 2026-12-11)

- Адреса: `https://psvita-ua-hub.bolgar-maxym.workers.dev`. Застосунок ходить лише по HTTPS з перевіркою
  сертифіката: каталог не підписується, тому захист від підміни дає тільки TLS. Ключів, які можна втратити, немає.
- D1 `psvita-ua-hub` (`f42cf85b-…`, регіон EEUR), R2 `psvita-ua-hub-files`.
- Cloudflare відповідає `403` на типові User-Agent ботів (наприклад, `Python-urllib`). Застосунок шле свій,
  `PSVitaUAHub/<версія>`; з ним і без заголовка відповідь `200`.

## Що Worker зберігає

- **D1:** каталог (`translations`, `variants`, `variant_files`, `screenshots`, `hub_releases`,
  `hub_files`) і статистику (`events`). У статистиці немає ні IP, ні країни, бо Worker їх не читає,
  а Workers Logs вимкнено (`observability`).
- **R2 `psvita-ua-hub-files`:** дельти й нові файли перекладів, картинки, файли хаба для автооновлення.
  Формат ключів описано в [FILLING.md](FILLING.md).
