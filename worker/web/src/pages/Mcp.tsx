import { useState } from "react";
import { Link } from "../router";

const COMMAND = "claude mcp add ps-vita-ua-hub -- npx -y ps-vita-ua-hub-mcp@latest";
const CONFIG = `{
  "mcpServers": {
    "ps-vita-ua-hub": {
      "command": "npx",
      "args": ["-y", "ps-vita-ua-hub-mcp@latest"]
    }
  }
}`;

const TOOLS: [name: string, what: string][] = [
  ["find_translation", "шукає гру в каталозі: новий це переклад чи оновлення"],
  ["check_submission", "збирає пакет із тек rePatch і гри, перевіряє його, картинки й опис на вашому комп'ютері, нічого не надсилає"],
  ["request_code", "надсилає код на вашу пошту"],
  ["submit", "надсилає заявку; якщо завантаження обірвалось, продовжує її"],
  ["submission_status", "показує стан заявки, зауваження й причину відмови"],
];

// The MCP server (../../../../mcp): what it is, how to add it to an agent, what it does.
export function Mcp() {
  return (
    <main className="page page--narrow page--stack">
      <h1>MCP для ШІ-агентів</h1>
      <p className="lead">Надішліть свій переклад у каталог просто з Claude чи іншого ШІ-агента, без форми на сайті.</p>

      <section className="box">
        <h2>Що це</h2>
        <p>
          MCP-сервер — невелика програма, яка дає вашому агенту інструменти PS Vita UA Hub. Вона безкоштовна й працює на вашому комп'ютері: агент сам збирає
          пакет із теки rePatch і розшифрованої гри, перевіряє його за правилами сайту, заповнює заявку й завантажує файли. Сама гра нікуди не надсилається. Без вашого коду з листа нічого не надішлеться.
        </p>
      </section>

      <section className="box">
        <h2>Як підключити</h2>
        <p>
          Потрібен Node.js 20 або новіший. Для <b>Claude Code</b> виконайте в терміналі:
        </p>
        <Snippet text={COMMAND} />
        <p>
          Для <b>Claude Desktop</b> та інших агентів додайте в налаштування MCP:
        </p>
        <Snippet text={CONFIG} />
        <p>Далі скажіть агенту: «надішли цей переклад у PS Vita UA Hub».</p>
      </section>

      <section className="box">
        <h2>Як це відбувається</h2>
        <ol className="install__steps">
          <li>Агент шукає гру в каталозі, збирає пакет і перевіряє ваші файли.</li>
          <li>Показує підсумок і питає про права на переклад і вашу пошту.</li>
          <li>На пошту приходить код. Назвіть його агенту, якщо згодні надіслати заявку.</li>
          <li>Файли завантажуються, кілька хвилин триває автоматична перевірка.</li>
          <li>Модератор переглядає заявку, і переклад з'являється в каталозі.</li>
        </ol>
      </section>

      <section className="box">
        <h2>Інструменти</h2>
        <ul className="plain-list">
          {TOOLS.map(([name, what]) => (
            <li key={name}>
              <span className="mono">{name}</span> — {what}.
            </li>
          ))}
        </ul>
        <p className="small muted">
          Сервер читає лише файли й теки, які передав агент, і надсилає пакет, картинки та опис тільки в PS Vita UA Hub. Зібрані пакети, номери й токени заявок лишаються на вашому комп'ютері.
        </p>
      </section>

      <p className="small muted">
        Ще не маєте перекладу? Почніть зі <Link href="/translators#skills">скілів для перекладачів</Link>. Зручніше вручну —{" "}
        <Link href="/upload">додайте переклад через сайт</Link>.
      </p>
    </main>
  );
}

function Snippet({ text }: { text: string }) {
  const [copied, setCopied] = useState(false);
  const copy = () =>
    navigator.clipboard.writeText(text).then(() => {
      setCopied(true);
      window.setTimeout(() => setCopied(false), 2000);
    });
  return (
    <div className="snippet">
      <pre className="mono small">{text}</pre>
      <button type="button" className="button button--ghost button--small" onClick={copy}>
        {copied ? "Скопійовано" : "Копіювати"}
      </button>
    </div>
  );
}
