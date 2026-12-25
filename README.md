<div align="center">

<img src="app/res/logo.png" width="112" alt="">

# PS Vita UA Hub

**Українізатори ігор для PS Vita. Вибираєш гру, натискаєш «Встановити», граєш українською.**

[Новини й допомога в Telegram](https://t.me/side_quest_ua) · [English](#english)

<img src="docs/screenshots/catalog.png" width="720" alt="Каталог PS Vita UA Hub: Hotline Miami, Hotline Miami 2: Wrong Number, Killzone: Mercenary, LittleBigPlanet, Rayman Legends">

</div>

## Що вміє

- **Ставить переклад однією кнопкою.** Сам знаходить ігри на консолі й показує, що для них є.
- **Не чіпає файлів гри.** Видалив переклад, і гра знову як була.
- **Сам готує консоль.** Якщо бракує плагіна rePatch, встановить його й попередить про перезавантаження.
- **Мало завантажує.** Качає лише відмінності, а повні файли збирає з твоєї копії гри прямо на консолі.
- **Переживає збої.** Зникла мережа чи сіла батарея посеред встановлення: продовжить з того ж місця.
- **Пояснює, якщо гра не та.** Інший регіон чи версія: покаже, яка саме потрібна. Якщо версія інша,
  а потрібні файли гри ті самі, дасть встановити все одно.
- **Питає, яку гру перекладати,** якщо на консолі кілька ігор, до яких підходить переклад.
- **Ставить і програми з каталогу.** Homebrew-програми українською встановлюються тією ж кнопкою, без VitaShell.
- Пошук, фільтр, скріншоти перекладів, оновлення перекладів і самого хаба.

Каталог, інструкція з встановлення й додавання перекладів: [psvita-ua-hub.bolgar-maxym.workers.dev](https://psvita-ua-hub.bolgar-maxym.workers.dev).

| Сторінка гри | Кілька ігор на консолі |
|:---:|:---:|
| <img src="docs/screenshots/game.png" width="400" alt="Сторінка гри LittleBigPlanet: усі перевірки перед встановленням пройдено"> | <img src="docs/screenshots/choose-game.png" width="400" alt="Діалог «Яку гру перекласти?»: чотири видання LittleBigPlanet"> |
| **Встановлення** | **Готово** |
| <img src="docs/screenshots/progress.png" width="400" alt="Встановлення перекладу LittleBigPlanet: завантаження, кроки"> | <img src="docs/screenshots/done.png" width="400" alt="LittleBigPlanet українською: переклад встановлено, підказка про мову системи"> |
| **Rayman Legends українською** | **LittleBigPlanet українською** |
| <img src="docs/screenshots/rayman-hall.jpg" width="400" alt="Rayman Legends українською: головна зала"> | <img src="docs/screenshots/lbp-story.jpg" width="400" alt="LittleBigPlanet українською: субтитри сюжетного ролика"> |

## Переклади

| Гра | Що перекладено | Потрібна гра | Автори |
|---|---|---|---|
| **Hotline Miami** | Увесь текст: діалоги, меню, підказки, рекорди, титри. Шрифти з І Ї Є Ґ, логотип, стартові екрани. Мова системи English | `PCSB00318` (Європа), `PCSE00249` (США), версія 01.01 | Переклад: Kurasagi (за підтримки LBK Publishing). Інтеграція з PS Vita: Maksym Bolhar, Claude |
| **Hotline Miami 2: Wrong Number** | Увесь текст: діалоги, меню, налаштування, маски, назви рівнів. Текстури з написами. Англійськими лишились логотип, назви актів, PAUSE і фінальні титри | `PCSB00511` (Європа), `PCSE00402` (США), версія 01.01 | Переклад: Дядько Олег. Інтеграція з PS Vita: Maksym Bolhar, Claude |
| **Killzone: Mercenary** | Увесь текст: меню, HUD, завдання, субтитри, документи «Розвідки». Озвучення без змін | `PCSF00243`, `PCSF00403` (Європа), `PCSA00107` (США), версія 01.12 | Переклад та інтеграція з PS Vita: Maksym Bolhar, Claude |
| **LittleBigPlanet** | Увесь текст: меню, навчання, субтитри, діалоги, предмети. Озвучення без змін | `PCSF00021`, `PCSF00516` (Європа), `PCSA00017`, `PCSA00549` (США), версія 01.22 | Переклад та інтеграція з PS Vita: Maksym Bolhar, Claude |
| **Rayman Legends** | Увесь текст, озвучений вступний ролик | `PCSB00360` (Європа), версія 01.01 | Переклад: Art-Kandy. Технічна допомога: Артем 'RippeR' Задорожній. Інтеграція з PS Vita: Maksym Bolhar, Claude |
| **Rayman Origins** | Увесь текст. Написи на малюнках і озвучення без змін | `PCSB00079` (Європа), версія 01.00 | Переклад: LordMaska. Шрифт: Даніліум. Узгодження з Rayman Legends: Art Kandy. Редактура: Krapka. Адаптація для PS Vita: Maksym Bolhar, Claude |

У каталог потрапляють лише завершені переклади.

## Що потрібно

- PS Vita з taiHEN (HENkaku, Ensō, h-encore). Перевірено на консолі з Ensō.
- У HENkaku Settings увімкнено **Enable Unsafe Homebrew**.
- Wi-Fi та місце на карті пам'яті. Скільки саме, хаб покаже перед встановленням.
- Своя копія гри. Title ID має збігатися з указаним у хабі. Версія теж бажано: з іншою хаб спершу перевірить файли гри.

Хаб не містить ігор і не роздає їхніх файлів.

## Встановлення

1. Завантаж [`UAHub.vpk`](https://psvita-ua-hub.bolgar-maxym.workers.dev/dl/UAHub.vpk) (останній з
   [Releases](https://github.com/BolgarMaxym97/ps-vita-ua-hub/releases/latest)), скопіюй на консоль і встанови
   через VitaShell. Покроково: [сторінка встановлення](https://psvita-ua-hub.bolgar-maxym.workers.dev/install).
2. Запусти **PS Vita UA Hub**. Якщо він попросить перезавантажити консоль, погодься.
3. Вибери гру й натисни «Встановити переклад».
4. Якщо після встановлення є підказка про мову, вибери в налаштуваннях гри саме її.

**Без комп'ютера, QR-кодом нижче:** у VitaShell затисни **←** на хрестовині й натисни **○**, наведи задню камеру на
код (тримай рівно, сантиметрів за 20). VitaShell завантажить `UAHub.vpk` і запропонує його встановити. Телефон за
цим кодом просто завантажить файл. Нові версії хаб пропонує сам, перевстановлювати VPK не треба.

<div align="center">
<table>
  <tr>
    <td align="center"><img src="docs/screenshots/livearea.png" width="440" alt="PS Vita UA Hub на головному екрані PS Vita"></td>
    <td align="center"><img src="docs/qr-uahub.png" width="160" alt="QR-код із посиланням на UAHub.vpk"><br><sub>UAHub.vpk</sub></td>
  </tr>
</table>
</div>

**Через каталог homebrew:** хаб є у [VitaDB Downloader](https://github.com/Rinnegatamante/VitaDB-Downloader),
[NeoVitaDB Downloader](https://github.com/robin994/NeoVitaDB-Downloader) і [VitaForge](https://github.com/josephinoo/vitaForge).
Якщо один із них уже є на консолі, введи в пошук `hub`, вибери **PS Vita UA Hub** і встанови. Застосунок
завантажиться й встановиться сам.

<div align="center">
<table>
  <tr>
    <td align="center"><img src="docs/screenshots/vitadb-downloader.png" width="280" alt="PS Vita UA Hub у VitaDB Downloader на PS Vita"><br><sub>VitaDB Downloader</sub></td>
    <td align="center"><img src="docs/screenshots/neovitadb.png" width="280" alt="PS Vita UA Hub у NeoVitaDB Downloader на PS Vita"><br><sub>NeoVitaDB Downloader</sub></td>
    <td align="center"><img src="docs/screenshots/vitaforge.png" width="280" alt="PS Vita UA Hub у VitaForge на PS Vita"><br><sub>VitaForge</sub></td>
  </tr>
</table>
</div>

## Що хаб змінює на консолі

| Де | Що |
|---|---|
| `ux0:rePatch/<Title ID>/` | файли перекладу. Чужі файли, які там уже були, зберігає й повертає при видаленні |
| `ur0:tai/` (або `ux0:tai/`) | плагін `repatch.skprx` і рядок для нього в `config.txt`, якщо rePatch ще немає. Поруч лишає копію `config.txt.uahub.bak` |
| `ux0:data/uahub/` | список встановленого, копія каталогу, картинки, журнал |

**Прибрати все:** спершу видали переклади в самому хабі, потім видали хаб з головного екрана й теку
`ux0:data/uahub`. Якщо rePatch більше не потрібен, прибери його рядок з `config.txt` і перезавантаж консоль.

**Консоль не запускається після зміни плагінів?** Увімкни її, утримуючи **L**: плагіни не завантажаться.

## Статистика

Після встановлення, видалення чи помилки хаб надсилає анонімний звіт: що сталося, версії, модель консолі, код
помилки й випадковий ID установки. Без IP, імені та облікового запису PSN. Вимикається в «Допомозі» (SELECT → △).

## Для розробників

```
app/      застосунок для консолі: C, VitaSDK, vita2d. core/ не залежить від Vita і тестується на комп'ютері
worker/   каталог, файли й сайт: Cloudflare Worker, D1, R2; worker/web — сайт (React), який сам збирає пакет перекладу
skills/   скіли для ШІ-агентів, які допомагають перекладати ігри
mcp/      MCP-сервер ps-vita-ua-hub-mcp: надіслати переклад з ШІ-агента
tools/    підготовка перекладів, картинок і випусків хаба для каталогу
```

```bash
# застосунок (потрібен VitaSDK)
cd app
cmake -S . -B build-vita && cmake --build build-vita   # build-vita/uahub.vpk
make -f Makefile.host test                             # тести ядра, macOS

# сервер і сайт
cd worker
npm ci && npm test
npm run dev:web    # сайт; API — з `npm run dev` поруч
```

Як це працює: каталог містить дельти VCDIFF. Хаб читає розшифрований оригінал гри, накладає дельту, звіряє SHA-256
і кладе готовий файл у `ux0:rePatch`. Формат каталогу описано в [CATALOG.md](worker/docs/CATALOG.md), додавання
перекладу в [FILLING.md](worker/docs/FILLING.md). Нові переклади віддаються в
[RSS і JSON](docs/FEED.md), розробка MCP — у [docs/MCP.md](docs/MCP.md).

**Маєш готовий переклад?** Додай його сам на [сайті](https://psvita-ua-hub.bolgar-maxym.workers.dev/upload):
перетягни теку rePatch (або ZIP) і розшифровану гру, сайт порахує дельти у браузері, перевірить пакет і передасть
на модерацію. Покроково: [для перекладачів](https://psvita-ua-hub.bolgar-maxym.workers.dev/translators),
[docs/UPLOAD.md](docs/UPLOAD.md). З ШІ-агента — через [MCP-сервер](mcp/README.md). Питання — у [Telegram](https://t.me/side_quest_ua).

## Ліцензія й подяки

Код хаба: [MIT](LICENSE). Використано [xdelta3](https://github.com/jmacd/xdelta) (Apache 2.0),
[cJSON](https://github.com/DaveGamble/cJSON) (MIT), [vita2d](https://github.com/xerpi/libvita2d) (MIT), шрифт
[Manrope](https://fonts.google.com/specimen/Manrope) (OFL), плагін rePatch reDux0 від його авторів. Схему самооновлення
підказав [VitaDB Downloader](https://github.com/Rinnegatamante/VitaDB-Downloader).

Це фанатський проєкт, не пов'язаний із Sony чи видавцями ігор. Назви й зображення ігор належать їхнім власникам.

## English

**PS Vita UA Hub** installs Ukrainian fan translations of PS Vita games. Pick a game, press one button, play.

It finds your games, sets up the rePatch plugin if it is missing, downloads a small delta and rebuilds the
translated files from your own copy on the console. Game files are never modified or distributed, and removing a
translation restores the game. Requires taiHEN with unsafe homebrew enabled. The interface is in Ukrainian.
Download [`UAHub.vpk`](https://github.com/BolgarMaxym97/ps-vita-ua-hub/releases/latest) and install it with VitaShell,
or search for `hub` in VitaDB Downloader, NeoVitaDB Downloader or VitaForge; the hub updates itself afterwards. Catalog and install guide: [psvita-ua-hub.bolgar-maxym.workers.dev](https://psvita-ua-hub.bolgar-maxym.workers.dev).
Translators add their work on the site's upload page: the browser computes the deltas from the translation folder and
the decrypted game, so no game files are uploaded.
