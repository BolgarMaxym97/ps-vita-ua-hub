import type { ReactNode } from "react";
import { GAMES_TITLE, gameRows, type GameRow } from "../games";
import { plural } from "../plural";
import { Link } from "../router";
import { useCatalog } from "../useCatalog";

// The article for those who search "games in Ukrainian on the PS Vita": the whole catalog as one table,
// and in short how a translation gets onto a console.
export function Games({ api }: { api: string }) {
  const catalog = useCatalog(api);
  return (
    <GamesArticle
      list={
        catalog.status === "ready" ? (
          <GamesTable rows={gameRows(catalog.items)} />
        ) : (
          <p className="muted">{catalog.status === "loading" ? "Завантажуємо список…" : "Не вдалося завантажити список. Спробуйте оновити сторінку."}</p>
        )
      }
    />
  );
}

export function GamesTable({ rows }: { rows: GameRow[] }) {
  return (
    <>
      <p>
        Зараз у каталозі {rows.length} {plural(rows.length, "переклад", "переклади", "перекладів")}. Натисніть на назву, щоб побачити опис, скріншоти й зміни.
      </p>
      <table className="games">
        <thead>
          <tr>
            <th scope="col">Гра</th>
            <th scope="col">Текст</th>
            <th scope="col">Регіон</th>
          </tr>
        </thead>
        <tbody>
          {rows.map((r) => (
            <tr key={r.slug}>
              <td>
                <Link href={`/t/${r.slug}`}>{r.title}</Link>
                {r.note && <div className="small muted">{r.note}</div>}
              </td>
              <td>{r.text}</td>
              <td>{r.regions}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </>
  );
}

export function GamesArticle({ list }: { list: ReactNode }) {
  return (
    <main className="page page--narrow page--stack">
      <h1>{GAMES_TITLE}</h1>
      <p className="lead">
        Української немає серед мов PS Vita, тому ігри для неї перекладають самі гравці. Такий переклад називають українізатором. Нижче всі переклади з
        нашого каталогу і те, як поставити їх на консоль. Вони безкоштовні.
      </p>

      <section className="box">
        <h2>Які ігри є українською</h2>
        {list}
        <p className="small muted">
          «Текст» — скільки тексту гри перекладено, за словами авторів; тире — автор не вказав. «Регіон» — для якого видання гри зроблено переклад. Точні
          Title ID і версія гри є на сторінці кожного перекладу.
        </p>
      </section>

      <section className="box">
        <h2>Як працює українізатор</h2>
        <ul className="plain-list">
          <li>
            <b>Патч</b> — переклад гри, яка у вас уже є. На картку пам'яті лягають лише файли з українським текстом, шрифтами й текстурами, а плагін rePatch
            підставляє їх під час запуску гри. Сама гра не змінюється.
          </li>
          <li>
            <b>Окрема програма (VPK)</b> — ставиться як новий значок на головному екрані. У таблиці такі переклади позначено.
          </li>
        </ul>
      </section>

      <section className="box">
        <h2>Як встановити переклад</h2>
        <p>
          Потрібні PS Vita або PS TV з <b>HENkaku</b> (Ensō, h-encore чи HENlo), Wi-Fi і ваша копія гри: встановлена на консоль або на картці. Якщо HENkaku ще
          немає, почніть з інструкції{" "}
          <a href="https://vita.hacks.guide/" target="_blank" rel="noreferrer">
            vita.hacks.guide
          </a>
          .
        </p>
        <ol className="install__steps">
          <li>
            Встановіть на консоль безкоштовний застосунок <b>PS Vita UA Hub</b>: через VitaShell або каталог homebrew, наприклад VitaDB Downloader.
          </li>
          <li>Відкрийте його і виберіть гру зі списку. Застосунок сам знайде її на консолі й перевірить Title ID і версію.</li>
          <li>Натисніть «Встановити переклад». Якщо плагіна rePatch немає, застосунок поставить його і попросить перезавантажити консоль.</li>
          <li>Запустіть гру. Якщо після встановлення була підказка про мову, виберіть саме її.</li>
        </ol>
        <div className="box__actions">
          <Link href="/install" className="button">
            Докладна інструкція
          </Link>
        </div>
      </section>

      <section className="box">
        <h2>Часті питання</h2>
        <dl className="faq">
          <dt>Чи працює переклад з ігровою карткою?</dt>
          <dd>Так. Файли перекладу лежать на картці пам'яті, тож підходить і гра на картці, і встановлена на консоль.</dd>
          <dt>У мене гра іншого регіону. Чи підійде переклад?</dt>
          <dd>Ні: Title ID має збігатися повністю, а в тієї самої гри з іншого регіону він інший. Потрібні Title ID вказано на сторінці перекладу.</dd>
          <dt>Чи треба оновлювати гру?</dt>
          <dd>
            Переклад зроблено для певної версії гри, застосунок покаже, для якої. З іншою версією він спершу перевірить файли гри: якщо вони не підходять,
            нічого не змінить.
          </dd>
          <dt>Чому гра досі англійською?</dt>
          <dd>
            Багато перекладів замінюють англійську мову гри. Виберіть English у налаштуваннях гри або консолі: що саме потрібно, написано на сторінці перекладу.
          </dd>
          <dt>Чи не зникнуть мої збереження?</dt>
          <dd>Патч не чіпає ні гру, ні збереження: ні коли ставиться, ні коли видаляється.</dd>
          <dt>Як видалити переклад?</dt>
          <dd>
            Відкрийте його сторінку в PS Vita UA Hub, натисніть □ і підтвердьте, утримуючи ✕. Гра знову буде такою, як до встановлення. Окрему програму
            видаляють з головного екрана, утримуючи її значок.
          </dd>
          <dt>Чи можна поставити переклад без HENkaku?</dt>
          <dd>Ні: без нього не працюють ні застосунок, ні плагін rePatch, який підставляє перекладені файли.</dd>
          <dt>Моєї гри немає у списку. Що робити?</dt>
          <dd>
            Стежте за новими перекладами через <a href="/feed/">RSS</a> або зробіть свій: на сторінці <Link href="/translators">для перекладачів</Link> є
            інструкції та інструменти.
          </dd>
        </dl>
      </section>
    </main>
  );
}
