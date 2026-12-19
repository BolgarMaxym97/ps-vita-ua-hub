import { ContactLinks } from "../components/ContactModal";
import { CONTACTS } from "../contacts";

// How to put PS Vita UA Hub on a console, for someone who has never done it: the VPK goes onto the
// memory card through VitaShell and is installed from there.
export function Install() {
  return (
    <main className="page page--narrow page--stack">
      <h1>Встановити PS Vita UA Hub</h1>
      <p className="lead">
        Застосунок на консолі, з якого переклади з каталогу ставляться однією кнопкою. Він сам перевіряє консоль і сам ставить плагін rePatch, якщо
        його немає.
      </p>

      <section className="box">
        <h2>Що потрібно</h2>
        <ul className="prose">
          <li>
            PS Vita або PS TV з <b>HENkaku</b> (Ensō, h-encore чи HENlo) і застосунком <b>VitaShell</b>. Якщо їх немає, спершу пройдіть інструкцію{" "}
            <a href="https://vita.hacks.guide/" target="_blank" rel="noreferrer">
              vita.hacks.guide
            </a>
            .
          </li>
          <li>
            У застосунку <b>Settings → HENkaku Settings</b> увімкнено <b>Enable Unsafe Homebrew</b>.
          </li>
          <li>Wi-Fi і трохи місця на картці пам'яті: скільки саме, хаб покаже перед встановленням перекладу.</li>
          <li>Своя копія гри, встановлена на консоль або на картці.</li>
        </ul>
      </section>

      <section className="box">
        <h2>Як встановити</h2>
        <ol className="install__steps">
          <li>
            <a className="button button--small" href={CONTACTS.appVpk} download>
              Завантажте UAHub.vpk
            </a>{" "}
            на комп'ютер. Посилання завжди веде на останню версію.
          </li>
          <li>
            Скопіюйте <span className="mono">UAHub.vpk</span> у корінь картки пам’яті одним зі способів:
            <ul className="prose">
              <li>
                <b>Через microSD (SD2Vita).</b> Повністю вимкніть консоль. Вставте microSD у кардридер комп’ютера й скопіюйте файл на картку
                поза теками. Безпечно витягніть картку, поверніть її в адаптер SD2Vita, вставте адаптер у консоль і ввімкніть її.
              </li>
              <li>
                <b>Через USB.</b> Під’єднайте консоль кабелем. У VitaShell натисніть <b>START</b>, виберіть <b>SELECT button → USB</b>,
                закрийте меню й натисніть <b>SELECT</b>. Скопіюйте файл на підключений диск і безпечно від’єднайте його.
              </li>
              <li>
                <b>Через FTP.</b> У VitaShell виберіть <b>START → SELECT button → FTP</b>, закрийте меню й натисніть <b>SELECT</b>.
                Під’єднайтеся за адресою з екрана через FileZilla та скопіюйте файл у <span className="mono">ux0:</span>.
              </li>
            </ul>
          </li>
          <li>
            На консолі відкрийте у <b>VitaShell</b> картку пам’яті (зазвичай <span className="mono">ux0:</span>), виберіть <span className="mono">UAHub.vpk</span>, натисніть <b>✕</b> і
            підтвердьте встановлення. VitaShell попередить про розширені права: це нормально, хабу вони потрібні, щоб поставити rePatch.
          </li>
          <li>На головному екрані з'явиться PS Vita UA Hub. Запустіть його. Якщо він попросить перезавантажити консоль, погодьтеся.</li>
          <li>Виберіть гру й натисніть «Встановити переклад».</li>
        </ol>
        <div className="install-qr">
          <img src="/qr-uahub.svg" width={148} height={148} alt="QR-код із посиланням на UAHub.vpk" />
          <div>
            <h3>Без комп'ютера</h3>
            <p className="small">
              У VitaShell затисніть <b>←</b> на хрестовині й натисніть <b>○</b>: відкриється камера. Наведіть задню камеру на код, тримаючи консоль рівно
              сантиметрів за 20 від екрана. VitaShell завантажить <span className="mono">UAHub.vpk</span> і запропонує його встановити. Телефон за цим
              кодом просто завантажить файл.
            </p>
          </div>
        </div>
        <div className="install-alt">
          <h3>Через каталог homebrew</h3>
          <p className="small">
            Хаб є у{" "}
            <a href="https://vitadb.rinnegatamante.eu/" target="_blank" rel="noreferrer">
              VitaDB Downloader
            </a>
            ,{" "}
            <a href="https://github.com/robin994/NeoVitaDB-Downloader" target="_blank" rel="noreferrer">
              NeoVitaDB Downloader
            </a>{" "}
            і{" "}
            <a href="https://vitaforge.josephinoo.dev" target="_blank" rel="noreferrer">
              VitaForge
            </a>
            . Якщо один із них уже є на консолі, відкрийте його, введіть у пошук <span className="mono">hub</span>, виберіть <b>PS Vita UA Hub</b> і
            встановіть: застосунок завантажиться й встановиться сам.
          </p>
          <div className="install-stores">
            <figure>
              <a href="/vitadb-downloader.png" target="_blank" rel="noreferrer">
                <img src="/vitadb-downloader.png" width={960} height={544} loading="lazy" alt="PS Vita UA Hub у VitaDB Downloader на PS Vita" />
              </a>
              <figcaption className="small muted">VitaDB Downloader</figcaption>
            </figure>
            <figure>
              <a href="/neovitadb.png" target="_blank" rel="noreferrer">
                <img src="/neovitadb.png" width={960} height={544} loading="lazy" alt="PS Vita UA Hub у NeoVitaDB Downloader на PS Vita" />
              </a>
              <figcaption className="small muted">NeoVitaDB Downloader</figcaption>
            </figure>
            <figure>
              <a href="/vitaforge.png" target="_blank" rel="noreferrer">
                <img src="/vitaforge.png" width={960} height={544} loading="lazy" alt="PS Vita UA Hub у VitaForge на PS Vita" />
              </a>
              <figcaption className="small muted">VitaForge</figcaption>
            </figure>
          </div>
        </div>
        <p className="small muted">
          Нові версії хаб пропонує сам, перевстановлювати VPK вручну не треба. Усі версії:{" "}
          <a href={CONTACTS.releases} target="_blank" rel="noreferrer">
            GitHub Releases
          </a>
          .
        </p>
      </section>

      <details className="box disclosure">
        <summary>
          <h2>Якщо не виходить</h2>
        </summary>
        <dl className="faq">
          <dt>«Unsafe homebrew вимкнено»</dt>
          <dd>Відкрийте Settings → HENkaku Settings, увімкніть «Enable Unsafe Homebrew» і запустіть хаб знову.</dd>
          <dt>Після встановлення rePatch консоль перезавантажилась, а хаб не відкривається</dt>
          <dd>
            Без Ensō HENkaku після перезавантаження вимикається. Запустіть h-encore чи HENlo знову, потім хаб: він продовжить з того самого місця.
          </dd>
          <dt>Консоль не запускається після зміни плагінів</dt>
          <dd>
            Увімкніть її, утримуючи <b>L</b>: плагіни не завантажаться. Хаб залишає копію налаштувань у{" "}
            <span className="mono">config.txt.uahub.bak</span>.
          </dd>
          <dt>«Інший регіон гри»</dt>
          <dd>Title ID вашої гри (напр. PCSB00360) має збігатися з указаним у каталозі: у грі іншого регіону інші файли.</dd>
          <dt>«Інша версія гри»</dt>
          <dd>
            Оновіть гру: … у куті LiveArea → «Перевірити оновлення». Або натисніть «Встановити все одно»: хаб спершу перевірить, чи підходять файли
            гри.
          </dd>
          <dt>«Не вистачає місця»</dt>
          <dd>Переклад розгортається на картці пам'яті повністю. Звільніть стільки, скільки показує хаб.</dd>
        </dl>
        <p className="small muted">Не допомогло — напишіть мені:</p>
        <ContactLinks />
      </details>
    </main>
  );
}
