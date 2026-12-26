# Розгортання Worker (вручну, один раз)

Worker `psvita-ua-hub` віддає каталог і файли, приймає статистику, роздає сайт і приймає заявки з перекладами. Він повністю окремий від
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
npx wrangler deploy                                         # друкує https://psvita-ua-hub.<акаунт>.workers.dev
curl https://psvita-ua-hub.<акаунт>.workers.dev/v1/health   # очікуй: ok
curl -s https://psvita-ua-hub.<акаунт>.workers.dev/v1/catalog | head -c 200
```

Базова адреса Worker живе в застосунку однією константою. Коли домен зміниться, міняється лише вона.

## Домен psvita.uagamehub.com

Сайт живе на `https://psvita.uagamehub.com` (`routes` і `vars.SITE_URL` у `wrangler.jsonc`; DNS і
сертифікат створює `wrangler deploy`). Адреса `workers.dev` — той самий Worker, і вона **має працювати
завжди**: на неї ходять застосунок, вебхук Telegram, `HUB_URL` GitHub Actions і всі, хто підключив MCP
чи RSS до переїзду. Не вимикай `workers_dev` і не перейменовуй Worker.

- `vars.MOVED_STATUS`: `""` — сторінки відкриваються на обох адресах; `"302"` або `"301"` — сторінки
  зі старої адреси ведуть на нову. `/my` і `/submission/*` лишаються: їхні cookie прив'язані до адреси.
  API, файли, RSS і завантаження не редиректяться ніколи (`worker/src/seo.ts`).
- Віджет Turnstile (спільний з 3DS) має містити `uagamehub.com` (разом з піддоменами) і `workers.dev`-адресу.
- У зоні `uagamehub.com` не вмикай Bot Fight Mode: він блокує RSS-читалки, ботів і MCP.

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

## Сайт і завантаження перекладів (2026-12)

Розгорнуто 2026-12-19: секрети, міграції 0003–0004, обкладинки, реліз v1.0.0 (`hub_releases` 1.0.0 опубліковано), деплой 3DS.

Сайт (`worker/web`) збирається під час `wrangler deploy` (`build` у `wrangler.jsonc`) і роздається
тим самим Worker. Все нижче робиш ти: прод я не чіпаю. Порядок важливий: спершу секрети й
міграція, потім деплой.

1. **Turnstile.** Dashboard → Turnstile → віджет `0x4AAAAAAGo6nXo3uDyUT5RF` (той самий, що й у 3DS)
   → Hostnames → додай `psvita-ua-hub.bolgar-maxym.workers.dev`. Secret key того ж віджета:
   ```bash
   npx wrangler secret put TURNSTILE_SECRET
   ```
   Окремий віджет теж можна: тоді його site key у `vars.TURNSTILE_SITE_KEY`.
2. **Сіль для лічильника заявок з IP** (IP не зберігаються):
   ```bash
   openssl rand -hex 32 | npx wrangler secret put IP_SALT_KEY
   ```
3. **Листи зі статусом.** Той самий Brevo, що й у 3DS (відправник `vars.EMAIL_FROM` уже підтверджено):
   ```bash
   npx wrangler secret put BREVO_API_KEY
   ```
4. **Глибока перевірка (`.github/workflows/validate-submission.yml`).** Workflow має бути в `main`
   репозиторію `BolgarMaxym97/ps-vita-ua-hub`. Fine-grained token лише на цей репозиторій,
   **Contents: Read and write**:
   ```bash
   npx wrangler secret put GH_DISPATCH_TOKEN
   V=$(openssl rand -hex 32)
   printf %s "$V" | gh secret set VERDICT_HMAC --repo BolgarMaxym97/ps-vita-ua-hub
   printf %s "$V" | npx wrangler secret put VERDICT_HMAC
   unset V
   gh variable set HUB_URL --repo BolgarMaxym97/ps-vita-ua-hub --body https://psvita-ua-hub.bolgar-maxym.workers.dev
   ```
   Локально: `HUB_URL=http://127.0.0.1:8787 SUBMISSION_ID=<id> VERDICT_HMAC=<з .dev.vars> npm run validate-submission`.
5. **Модерація в Telegram — окремий бот для Vita.** @BotFather → /newbot (натисни в ньому Start),
   свій ID — від @userinfobot:
   ```bash
   npx wrangler secret put TG_BOT_TOKEN
   npx wrangler secret put ADMIN_TG_ID
   W=$(openssl rand -hex 32); printf %s "$W" | npx wrangler secret put TG_WEBHOOK_SECRET
   # після deploy (у тій самій сесії шелу, щоб $W був):
   read -s T; curl -s "https://api.telegram.org/bot$T/setWebhook" -d url=https://psvita-ua-hub.bolgar-maxym.workers.dev/v1/tg/webhook \
     -d secret_token="$W" -d 'allowed_updates=["callback_query"]'; unset T W
   ```
   Очікуй `{"ok":true,"result":true,"description":"Webhook was set"}`. Переклад з повідомлення
   перевіряєш на консолі через `tools/apply-vita-package.py package.zip <гра> --patch <оновлення>`.
6. **Прибирання R2** (запасний варіант до щогодинного Cron):
   ```bash
   npx wrangler r2 bucket lifecycle add psvita-ua-hub-files incoming-cleanup incoming/ --expire-days 14 --force
   ```
7. **Міграції й деплой:**
   ```bash
   npx wrangler d1 migrations apply psvita-ua-hub --remote   # очікуй 0003_web_image.sql ✅, 0004_submissions.sql ✅
   npx wrangler deploy
   curl -s https://psvita-ua-hub.bolgar-maxym.workers.dev/v1/upload/status   # очікуй {"open":true,"reason":null,...}
   curl -s -o /dev/null -w "%{http_code}\n" https://psvita-ua-hub.bolgar-maxym.workers.dev/translators   # очікуй 200
   ```
8. **Обкладинки 4 ігор** (згенеровано `tools/make-pictures.py --web`): з `worker/` запусти
   `../../<гра>-ps-vita-ua/work/hub/web/upload.sh` для killzone-mercenary, little-big-planet,
   rayman-legends, rayman-origins. Кожен кладе `web.jpg` у R2 і оновлює рядок у D1.
9. **3DS-сайт:** у `3ds-ua-hub/worker/web/src/platforms.ts` посилання на Vita більше не «скоро».
   Деплой 3DS — після кроку 7, щоб посилання не вело на сайт без сторінок.

Закрити прийом: `vars.UPLOADS_ENABLED` будь-що, крім `"true"`, і `wrangler deploy`. Форма закривається
й сама, коли в R2 лишилося б менше 1 ГБ вільного місця з 10 ГБ.

**Форма «Повідомити про проблему»** йде в того самого бота, а заявка про переклад з `owner_email` —
ще й листом автору (не більше 10 на переклад і 50 на все за добу).

**Програми VPK за посиланням.** Файл лишається на сервері автора; Cron щодня перевіряє посилання
(розмір) і ховає запис з каталогу, поки воно не запрацює знову. Застосунок (з 1.0.0) завантажує VPK через
`GET /v1/vpk/<slug>` (Worker бере посилання з D1 і передає байти, з Range), звіряє розмір і sha256 з
каталогу, розпаковує й ставить через системний інсталятор. Сайт дає й пряме посилання на VPK.

## MCP, стрічка новин і резервний модератор

Порядок важливий: код звертається до нових таблиць, тож спершу міграції.

1. **Резервний модератор** (необов'язково). Людина натискає **Start** у боті Vita, інакше Telegram не дасть їй
   писати; свій ID дізнається в @userinfobot:
   ```bash
   npx wrangler secret put BACKUP_TG_ID
   ```
   Заявка, яка чекає рішення понад `vars.BACKUP_AFTER_HOURS` (24) годин, з наступним Cron приходить і їй: ті самі
   кнопки, без пошти автора. Вирішує той, хто натисне перший. Вимкнути: `npx wrangler secret delete BACKUP_TG_ID`.
2. **Міграції й деплой:**
   ```bash
   npx wrangler d1 migrations apply psvita-ua-hub --remote   # очікуй 0005_backup_moderator, 0006_catalog_events, 0007_email_codes ✅
   npx wrangler deploy
   curl -s "https://psvita-ua-hub.bolgar-maxym.workers.dev/api/v1/updates?limit=1"            # очікуй {"items":[{"id":"new-…
   curl -s -o /dev/null -w "%{http_code}\n" https://psvita-ua-hub.bolgar-maxym.workers.dev/feed/   # очікуй 200
   curl -s -o /dev/null -w "%{http_code}\n" https://psvita-ua-hub.bolgar-maxym.workers.dev/mcp     # очікуй 200
   ```
3. **MCP-сервер** викладається разом із сайтом (`worker/web/mcp-file.ts`), тож перед першим деплоєм потрібен
   `npm ci` у `mcp/`. Подробиці: [docs/MCP.md](../../docs/MCP.md).

Стрічка: [docs/FEED.md](../../docs/FEED.md). Події пишуть тригери на `translations`, тож переклад, доданий руками
через SQL, теж у неї потрапляє.
