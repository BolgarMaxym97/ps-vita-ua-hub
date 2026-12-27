import { ContactLinks } from "../components/ContactModal";
import { Snippet } from "../components/Snippet";

const SITE = "https://psvita.uagamehub.com";
const DOCS = "https://github.com/BolgarMaxym97/ps-vita-ua-hub/blob/main/docs";

// The API for other websites and bots, in short; docs/FEED.md has every field. There is no API by
// token here yet, unlike the 3DS UA Hub's /v1/partner/*: the page names no address for it.
export function ApiDocs() {
  return (
    <main className="page page--narrow page--stack">
      <h1>API для сайтів і ботів</h1>
      <p className="lead">Показуйте українські переклади для PS Vita на своєму сайті або повідомляйте про нові. Новини відкриті для всіх, доступ до каталогу з файлами — за токеном.</p>

      <section className="box">
        <h2>Нові переклади: без токена</h2>
        <p>Публічні адреси лише для читання. Підходять для ботів, каналів і новин на сайті.</p>
        <ul className="plain-list">
          <li>
            <a href="/feed/" className="mono">
              /feed/
            </a>{" "}
            — RSS, останні 30 подій. <span className="mono">?type=new</span> лишає тільки нові переклади, <span className="mono">?type=update</span> — тільки
            оновлення.
          </li>
          <li>
            <a href="/api/v1/updates" className="mono">
              /api/v1/updates
            </a>{" "}
            — ті самі події в JSON. Параметри: <span className="mono">since</span>, <span className="mono">until</span>, <span className="mono">type</span>,{" "}
            <span className="mono">limit</span> (до 100), <span className="mono">page</span>.
          </li>
        </ul>
        <Snippet text={`curl "${SITE}/api/v1/updates?type=new&limit=5"`} />
        <p>
          У кожній події є назва гри, Title ID, автори, версія, список змін, обкладинка й посилання на сторінку перекладу. Опитуйте не частіше ніж раз на 15
          хвилин і надсилайте <span className="mono">If-None-Match</span>: якщо нового немає, прийде <span className="mono">304</span>.
        </p>
        <p className="small muted">
          Усі поля, приклад відповіді й коди помилок:{" "}
          <a href={`${DOCS}/FEED.md`} target="_blank" rel="noreferrer">
            FEED.md на GitHub
          </a>
          .
        </p>
      </section>

      <section className="box">
        <h2>Каталог і файли: за токеном</h2>
        <p>
          Хочете розмістити на своєму сайті весь каталог або файли перекладів? Для цього потрібен токен. Щоб його отримати, напишіть мені, що у вас за сайт і як
          плануєте показувати переклади: домовимося про доступ, формат і ліміти.
        </p>
        <ContactLinks />
      </section>

      <section className="box">
        <h2>Правила</h2>
        <ul className="plain-list">
          <li>Біля кожного перекладу показуйте його авторів.</li>
          <li>Ведіть людей на сторінку перекладу в PS Vita UA Hub: там видання й версії гри та інструкція зі встановлення.</li>
          <li>Якщо переклад зник з каталогу, приберіть його й у себе.</li>
        </ul>
      </section>
    </main>
  );
}
