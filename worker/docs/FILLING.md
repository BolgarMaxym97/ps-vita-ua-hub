# Як наповнювати каталог

Каталог не прив'язаний до жодної гри. Він має три рівні:

- **переклад** (`translations`) — один запис у застосунку;
- **варіант** (`variants`) — одна збірка гри, яку може мати консоль: title id і `APP_VER`
  (версія оновлення, а якщо його немає — версія гри). EU і US — різні варіанти, як і 01.00 та 01.01;
- **файли варіанта** (`variant_files`) — скільки завгодно. Кожен потрапляє в `ux0:rePatch/<TID>/<path>`:
  - `delta` — консоль збирає файл зі свого оригіналу (`source`: `app` — гра, `patch` — оновлення)
    і VCDIFF-дельти. Хеш оригіналу перевіряється, тому чужа копія гри нічого не зіпсує;
  - `new` — файл, якого в грі немає. Завантажується як є.

Застосунок сам вибирає варіант за TID і `APP_VER` консолі. Якщо підхожого варіанта немає, він
просить оновити гру, але дає встановити все одно, якщо файли гри збігаються з оригіналами якогось варіанта
того самого TID. Тому варіант для кожної версії гри потрібен лише тоді, коли файли, які змінює переклад,
у ній інші.

## Ключі R2

| Що | Ключ |
|---|---|
| Файл перекладу | `<slug>/<version>/<TID>-<APPVER без крапки>/<path>` + `.vcdiff` для `delta` |
| Іконка 128×128 | `<slug>/icon.png` |
| Банер 960×150 | `<slug>/banner.jpg` |
| Знімки 960×544, до 6 | `<slug>/shots/<1..6>.jpg` |
| Файли хаба | `hub/<version>/<path>` |

Файли з версією в ключі ніколи не змінюються, тому нова версія перекладу завжди лягає під нові
ключі. Картинки замінюються на місці, їхній sha256 лежить у рядку перекладу.

## Новий переклад або нова версія

1. **Файли варіанта.** Для кожної збірки гри запусти:
   ```bash
   python3 tools/make-vita-variant.py --slug my-game --version 1.0.0 --tid PCSB00000 --app-ver 01.01 --region EU \
     --delta data/text.bin  patch  <оригінал з оновлення>  <змінений> \
     --delta data/movie.mp4 app    <оригінал з гри>        <змінений> \
     --new   data/extra.dat        <новий файл> \
     --out work/hub/eu-0101
   ```
   Інструмент робить дельти (`xdelta3 -e -9 -S djw -A`) і декодує кожну назад для перевірки.
   Результат: `r2/` з ключами, `variant.json`, `variant.sql` і `upload.sh`.

2. **Рядок перекладу** (один раз, далі тільки `UPDATE`). Поки `published = 0`, це чернетка:
   ```sql
   INSERT INTO translations (slug, title, version, released_at, description, changelog, authors, authors_url,
                             text_pct, textures_pct, voice, hint, published)
   VALUES ('my-game', 'My Game', '1.0.0', '2026-12-11', 'Що перекладено', NULL, 'Автори', 'https://…',
           100, 80, 0, 'У налаштуваннях гри вибери English', 0);
   ```
   ```bash
   npx wrangler d1 execute psvita-ua-hub --remote --command "<SQL вище>"
   ```

3. **Завантаження:** `sh work/hub/eu-0101/upload.sh` (з `worker/`). Скрипт кладе файли в R2 і
   замінює рядки варіанта в D1. Для кожного варіанта — свій `upload.sh`.

4. **Картинки** (необов'язково; рядок перекладу вже має бути):
   ```bash
   python3 tools/make-pictures.py --slug my-game --icon icon0.png --art pic0.png --art-y 105 \
     --shot 1.png 'Головне меню' --shot 2.png 'Перший рівень' --out work/hub/pictures
   ```
   `icon0.png` і `pic0.png` лежать у `sce_sys/` гри, знімки робить консоль (PS+START). Глянь `preview.png`, за
   потреби зміни `--art-y`, потім `sh work/hub/pictures/upload.sh` (з `worker/`). Потрібен Pillow.

5. **Публікація:**
   ```sql
   UPDATE translations SET published = 1, updated_at = strftime('%Y-%m-%dT%H:%M:%SZ', 'now') WHERE slug = 'my-game';
   ```
   Консолі побачать зміни протягом `CATALOG_CACHE_SECONDS` (60 с).

**Нова версія перекладу:** перезбери кожен варіант з новим `--version`, завантаж, потім в одному
`UPDATE` зміни `version`, `changelog`, `released_at` і `updated_at`. Старі ключі R2 можна видалити,
коли нова версія вже в каталозі.

**Варіант більше не підтримується:**
`DELETE FROM variants WHERE slug = … AND title_id = … AND app_ver = …` (його файли видаляться каскадом).

## Реліз хаба (автооновлення)

```bash
python3 tools/make-hub-release.py --version 1.1.0 [--min-version 1.0.0] --notes "Що нового" UAHub.vpk --out work/hub-1.1.0
sh work/hub-1.1.0/upload.sh                      # файли в R2, реліз у D1 як чернетка
npx wrangler d1 execute psvita-ua-hub --remote --command "UPDATE hub_releases SET published = 1 WHERE version = '1.1.0'"
```

Каталог показує найновіший опублікований реліз (за номером версії). Якщо задано `min_version`,
старіші хаби мусять оновитися, перш ніж показати каталог.
