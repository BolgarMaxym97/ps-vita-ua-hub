import { useEffect, type ReactNode } from "react";
import skills from "virtual:skills";
import { formatDate } from "../api";
import { Link } from "../router";

const SCRIPT = "https://github.com/BolgarMaxym97/ps-vita-ua-hub/blob/main/tools/make-vita-variant.py";

// For translators: the AI skills, and step by step how to send a finished translation (/translators#upload,
// the upload page links here). docs/UPLOAD.md says the same for the repository.
export function Translators() {
  // The SPA router does not scroll to #upload by itself.
  useEffect(() => {
    if (location.hash) document.getElementById(location.hash.slice(1))?.scrollIntoView();
  }, []);

  return (
    <main className="page page--narrow page--stack">
      <h1>Для перекладачів</h1>
      <p className="lead">Як зробити українізатор гри для PS Vita з ШІ-агентом і додати його в каталог.</p>

      <section className="box">
        <h2>Скіли для ШІ-агента</h2>
        <p>
          Покрокові інструкції для ШІ-агента (Claude Code та інших), з якими він веде переклад від розшифрованої власної гри до готової теки rePatch:
          пошук тексту й шрифтів в архівах гри, літери <b>і ї є ґ</b> у шрифті, вміщення тексту, переклад пакетами з глосарієм, текстури з написами,
          перевірка на консолі. На кожному етапі агент зупиняється й показує результат.
        </p>
        <ul className="plain-list">
          <li>
            <b>Claude Code:</b> розпакуйте архів і скопіюйте теку <span className="mono">{skills.skills[0]}</span> у{" "}
            <span className="mono">~/.claude/skills/</span>. Далі просто попросіть агента зробити українізатор гри.
          </li>
          <li>
            <b>Інші агенти:</b> додайте <span className="mono">SKILL.md</span> і файли з <span className="mono">references/</span> як інструкції до проєкту.
          </li>
          <li>Працюйте лише з власною копією гри. Публікується тільки переклад, без файлів гри.</li>
        </ul>
        <div className="box__actions">
          <a className="button" href={skills.url} download>
            Завантажити скіли (.zip)
          </a>
          <span className="small muted">
            {Math.ceil(skills.size / 1024)} КБ · оновлено {formatDate(skills.updated)}
          </span>
        </div>
      </section>

      <section className="box" id="upload">
        <h2>Як надіслати переклад</h2>
        <p>
          На консолі переклад — це тека <span className="mono">ux0:rePatch/&lt;Title ID&gt;</span> з файлами гри, які ви змінили: консоль бере їх замість
          оригінальних, а сама гра лишається як була. Гравцям ці файли цілими не потрібні: у кожного є своя копія гри. Тому сайт порівнює ваші файли з
          оригінальними й надсилає лише різницю — зазвичай кілька мегабайтів навіть для гри на кілька гігабайтів. Застосунок PS Vita UA Hub на консолі
          гравця збирає з неї точно ваші файли.
        </p>

        <h3>Що знадобиться</h3>
        <ul className="plain-list">
          <li>Переклад, перевірений на консолі через rePatch.</li>
          <li>
            Та сама гра на комп'ютері, <b>розшифрована</b>, з консолі, на якій ви перевіряли переклад, — і її оновлення, якщо гра оновлена.
          </li>
          <li>Комп'ютер з Chrome, Edge або Firefox. Телефон не підійде: потрібні теки й кілька ГБ пам'яті.</li>
        </ul>

        <Step n={1} title="Скопіюйте теку перекладу">
          <p>
            Візьміть <span className="mono">ux0:rePatch/&lt;Title ID&gt;</span> з консолі (або з вашого проєкту) — саме ту, з якою гра працює. Усередині
            шляхи такі самі, як у грі: <span className="mono">PCSB00079/data/localisation/localisation.loc</span>, без <span className="mono">app/</span> чи{" "}
            <span className="mono">patch/</span>. Лише змінені й нові файли: зайві однакові з грою сайт пропустить сам.
          </p>
        </Step>

        <Step n={2} title="Скопіюйте розшифровану гру">
          <ol className="prose">
            <li>
              На консолі відкрийте <b>VitaShell</b>, зайдіть у <span className="mono">ux0:app/</span> і наведіть на теку гри (її Title ID, напр.{" "}
              <span className="mono">PCSB00079</span>).
            </li>
            <li>
              Натисніть <b>△</b> → <b>Open decrypted</b>. Тепер ви бачите файли гри розшифрованими.
            </li>
            <li>
              Підключіть консоль до комп'ютера: <b>START → USB</b> (кабель) або <b>SELECT</b> — FTP (адреса з'явиться на екрані, відкрийте її в
              FileZilla). Скопіюйте теку гри на комп'ютер.
            </li>
            <li>
              Якщо гра оновлена, так само скопіюйте <span className="mono">ux0:patch/&lt;Title ID&gt;</span>: переклад має лягати на ті файли, які гра
              бачить з оновленням.
            </li>
          </ol>
          <p className="small muted">
            Не хочете копіювати гігабайти? Досить теки <span className="mono">sce_sys</span> і тих самих файлів, які є у вашій теці перекладу, на тих самих
            шляхах. Але <b>всіх</b>: файл, якого не знайдеться в теці гри, сайт вважатиме новим і надішле цілим.
          </p>
          <p className="small muted">
            Гра, скопійована без «Open decrypted», зашифрована — сайт так і скаже. Можна розшифрувати її й на комп'ютері (psvpfstools з файлом ліцензії
            .rif), якщо вмієте.
          </p>
        </Step>

        <Step n={3} title="Зберіть пакет на сайті">
          <ol className="prose">
            <li>
              <Link href="/upload">Додати переклад</Link> → «Далі» → <b>Зібрати з тек</b>.
            </li>
            <li>
              Перетягніть теку перекладу в перше поле, а теку гри (і окремо теку оновлення) — у друге. Сайт прочитає з{" "}
              <span className="mono">sce_sys/param.sfo</span> назву, Title ID, версію гри й регіон.
            </li>
            <li>
              Натисніть <b>Зібрати пакет</b>. Браузер порахує різницю для кожного файлу й одразу перевірить, що з неї виходить саме ваш файл. Гра
              нікуди не вивантажується. Велика гра — кілька хвилин.
            </li>
            <li>
              Переклад працює на кількох виданнях (EU, US…)? <b>Додати ще одне видання гри</b> — і так само теки перекладу й гри для нього.
            </li>
          </ol>
        </Step>

        <Step n={4} title="Картинки, опис, відправка">
          <p>
            Іконку й банер сайт зробить з картинок самої гри (<span className="mono">sce_sys/icon0.png</span>, <span className="mono">pic0.png</span>);
            частину картинки для банера можна вибрати повзунком або завантажити свою. Скріншоти — знімки з консолі (PS + START), до шести. Далі опис для
            гравців без технічних слів, підказка після встановлення (напр. «виберіть мову English»), якщо вона потрібна, і email: на нього прийдуть статус
            заявки й коди для майбутніх оновлень.
          </p>
          <p>
            Після відправки сервер ще раз перевіряє кожен байт, модератор встановлює переклад на консолі, і він з'являється в каталозі та в застосунку.
            Статус — у <Link href="/my">«Моїх заявках»</Link> і в листах.
          </p>
        </Step>

        <h3>Якщо сайт показав помилку</h3>
        <dl className="faq">
          <Faq q="«Гра зашифрована»">Тека гри скопійована без «Open decrypted». Скопіюйте ще раз, як у кроці 2.</Faq>
          <Faq q="«Тека перекладу для …, а гра — …»">Теки від різних ігор чи видань. Title ID теки перекладу й гри мають збігатися.</Faq>
          <Faq q="«Усі файли з теки перекладу такі самі, як у грі»">У полі перекладу опинилась тека гри, або переклад скопійовано не туди.</Faq>
          <Faq q="«Потрібна й тека самої гри, не лише оновлення»">
            Оновлення містить лише частину файлів, решта береться з гри. Додайте <span className="mono">ux0:app/&lt;Title ID&gt;</span>.
          </Faq>
          <Faq q="«У шляху лише латинські літери…»">Файл з кирилицею чи спецсимволами в імені — у грі таких немає. Перевірте, що тека саме з консолі.</Faq>
          <Faq q="«Програми й модулі гри у перекладі заборонені»">
            Модулі (<span className="mono">.suprx</span>, <span className="mono">.self</span>…) не публікуються. Якщо переклад без них не працює — напишіть мені.
          </Faq>
          <Faq q="«Пакет вийшов … МБ, а можна до 50 МБ»">
            Найчастіше це великий новий файл, якого немає в теці гри (див. крок 2), або архів гри, перепакований цілком. Напишіть мені — розберемось.
          </Faq>
          <Faq q="«Браузеру забракло пам'яті»">Закрийте інші вкладки або спробуйте інший браузер на комп'ютері.</Faq>
        </dl>

        <h3>Для тих, хто збирає скриптом</h3>
        <p className="small">
          <a href={SCRIPT}>tools/make-vita-variant.py</a> з <span className="mono">--package</span> збирає такий самий пакет локально (потрібні Python і
          xdelta3). На сайті — <b>Готовий пакет (скрипт)</b>.
        </p>

        <div className="box__actions">
          <Link href="/upload" className="button">
            Додати переклад
          </Link>
        </div>
      </section>
    </main>
  );
}

function Step({ n, title, children }: { n: number; title: string; children: ReactNode }) {
  return (
    <div className="guide-step">
      <h3>
        <span className="guide-step__n">{n}</span> {title}
      </h3>
      {children}
    </div>
  );
}

function Faq({ q, children }: { q: string; children: ReactNode }) {
  return (
    <>
      <dt className="strong">{q}</dt>
      <dd className="small muted">{children}</dd>
    </>
  );
}
