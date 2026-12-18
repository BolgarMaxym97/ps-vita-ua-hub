import { useEffect, useRef, useState, type ReactNode } from "react";
import { linkProblem } from "../../../src/link";
import {
  captionProblem, checkForm, hintProblem, MAX_CAPTION, MAX_HINT, MAX_PATCH_BYTES, MAX_SHOTS, regionOf, REGIONS,
  type FieldError, type Region, type SubmissionFormat, type SubmissionMeta, type SubmissionVariant, type UploadPart,
} from "../../../src/submission-form";
import type { Issue, Manifest } from "../../../src/validate/package";
import { buildPackage, type BuildProgress } from "../builder/build";
import { classify, fromDrop, fromFileList, type Classified, type PickedFolder } from "../builder/folders";
import type { BuildResult, Edition } from "../builder/protocol";
import { checkPackageFile, checkPicture, checkWebPicture, mb } from "../checkFiles";
import type { ContactReason } from "../components/ContactModal";
import { bannerRange, makeBanner, makeIcon, makeShot, makeWebImage, type Made } from "../pictures";
import { Link } from "../router";
import { fetchCatalog, regionLabel, type CatalogItem } from "../api";
import { ApiError, createSubmission, finalizeSubmission, requestOwnerCode, uploadPart, uploadStatus, verifyOwnerCode, type NewSubmission } from "../submissions";
import { Turnstile } from "../components/Turnstile";

const STEPS = ["Правила", "Файли", "Інформація", "Відправка"];

// A picture the page made, with what the checks said about it.
interface Picture extends Made {
  issues: Issue[];
  sha256: string;
}

interface ShotPick {
  key: string;
  picture: Picture | null; // null while it is being made
  error: string | null;
  caption: string;
}

type GameFolder = Extract<Classified, { kind: "game" }>;
type RepatchFolder = Extract<Classified, { kind: "repatch" }>;

// One edition of the game the translation fits: the author's rePatch folder and the decrypted game
// (and its update when it has one).
interface EditionPick {
  key: string;
  repatch: RepatchFolder | null;
  games: GameFolder[];
  problems: string[]; // about the folders picked
  region: Region | "";
}

// The package to upload: built here from the folders, or made by the script.
interface Built {
  blob: Blob;
  sha256: string;
  manifest: Manifest;
  issues: Issue[];
  skipped: string[];
}

const EMPTY_META = { title: "", version: "1.0.0", authors: "", authors_url: "", description: "", changelog: "", text_pct: "100", textures_pct: "", hint: "" };
type MetaFields = typeof EMPTY_META;

const newEdition = (): EditionPick => ({ key: crypto.randomUUID(), repatch: null, games: [], problems: [], region: "" });

export function Upload({ api, onContact }: { api: string; onContact: (reason: ContactReason) => void }) {
  const [step, setStep] = useState(1);
  const [gate, setGate] = useState<{ open: boolean; turnstile: string } | null>(null);
  const [editions, setEditions] = useState<EditionPick[]>([newEdition()]);
  const [source, setSource] = useState<"folders" | "package">("folders");
  const [built, setBuilt] = useState<Built | null>(null);
  const [building, setBuilding] = useState<BuildProgress | null>(null);
  const [buildError, setBuildError] = useState<string | null>(null);
  const cancelBuild = useRef<(() => void) | null>(null);
  const [icon, setIcon] = useState<Picture | null>(null);
  const [banner, setBanner] = useState<Picture | null>(null);
  const [bannerSource, setBannerSource] = useState<{ file: Blob; top: number; max: number } | null>(null);
  const [shots, setShots] = useState<ShotPick[]>([]);
  const [web, setWeb] = useState<Picture | null>(null);
  const [pictureError, setPictureError] = useState<string | null>(null);
  const [meta, setMeta] = useState<MetaFields>(EMPTY_META);
  const [voice, setVoice] = useState(false);
  const [email, setEmail] = useState("");
  const [errors, setErrors] = useState<FieldError[]>([]);
  // An update of a translation already in the catalog: which one; its owner proves it by a code
  // sent to their email.
  const [mode, setMode] = useState<"new" | "update">(() => (new URLSearchParams(location.search).has("update") ? "update" : "new"));
  const [catalog, setCatalog] = useState<CatalogItem[] | null>(null);
  const [target, setTarget] = useState(() => new URLSearchParams(location.search).get("update") ?? "");
  const [ownerConfirmed, setOwnerConfirmed] = useState(false);
  const current = catalog?.find((t) => t.slug === target) ?? null;
  // A translation of a game, or a homebrew program by link (a VPK on its author's server). An update
  // stays what the translation is.
  const [chosenFormat, setFormat] = useState<SubmissionFormat>("patch");
  const format: SubmissionFormat = mode === "update" && current ? (current.kind ?? "patch") : chosenFormat;
  const vpk = format === "vpk";
  const [vpkUrl, setVpkUrl] = useState("");
  const vpkProblem = vpkUrl.trim() === "" ? null : linkProblem(vpkUrl.trim());

  useEffect(() => {
    if (mode !== "update" || catalog) return;
    fetchCatalog(api)
      .then(setCatalog)
      .catch((e: unknown) => onContact(failure(e)));
  }, [api, mode, catalog, onContact]);

  // What the catalog says now is the starting point of the update's form.
  useEffect(() => {
    if (!current) return;
    setMeta({
      title: current.title,
      version: current.version,
      authors: current.authors ?? "",
      authors_url: current.authors_url ?? "",
      description: current.description ?? "",
      changelog: "",
      text_pct: current.text === null ? "" : String(current.text),
      textures_pct: current.textures === null ? "" : String(current.textures),
      hint: current.hint ?? "",
    });
    setVoice(current.voice);
  }, [current]);

  useEffect(() => {
    uploadStatus(api)
      .then((s) => {
        setGate({ open: s.open, turnstile: s.turnstile });
        if (!s.open) onContact(closedReason(s.reason));
      })
      .catch((e: unknown) => {
        setGate({ open: false, turnstile: "" });
        onContact(failure(e));
      });
  }, [api, onContact]);

  useEffect(() => () => cancelBuild.current?.(), []);

  // --- folders

  const resetBuild = () => {
    cancelBuild.current?.();
    cancelBuild.current = null;
    setBuilding(null);
    setBuilt(null);
    setBuildError(null);
  };

  const addFolders = async (key: string, folders: PickedFolder[]) => {
    resetBuild();
    const found = await Promise.all(folders.map(classify));
    setEditions((old) =>
      old.map((e) => {
        if (e.key !== key) return e;
        let { repatch, games } = e;
        const problems: string[] = [];
        for (const c of found) {
          if (c.kind === "repatch") repatch = c;
          else if (c.kind === "game") games = [...games.filter((g) => g.update !== c.update), c];
          else if (c.kind === "encrypted") {
            problems.push(`«${c.folder.name}»: гра зашифрована. Скопіюйте її з консолі розшифрованою — VitaShell, «Open decrypted» (див. інструкцію).`);
          } else problems.push(`«${c.folder.name}»: ${c.reason}.`);
        }
        const app = games.find((g) => !g.update);
        return { ...e, repatch, games, problems, region: e.region || (app ? (regionOf(app.sfo.tid) ?? "") : "") };
      }),
    );
    const app = found.find((c): c is GameFolder => c.kind === "game" && !c.update);
    if (app) {
      setMeta((old) => (old.title ? old : { ...old, title: app.sfo.title }));
      await picturesFromGame(app.folder);
    }
  };

  // The game's own pictures are the first choice for the icon and the banner.
  const picturesFromGame = async (folder: PickedFolder) => {
    const icon0 = folder.files.get("sce_sys/icon0.png");
    const pic0 = folder.files.get("sce_sys/pic0.png") ?? folder.files.get("sce_sys/livearea/contents/bg.png") ?? folder.files.get("sce_sys/livearea/contents/bg0.png");
    if (icon0 && !icon) await pickIcon(icon0);
    if (pic0 && !banner) await pickBannerSource(pic0);
  };

  const editionOf = (e: EditionPick) => {
    const app = e.games.find((g) => !g.update) ?? null;
    const patch = e.games.find((g) => g.update) ?? null;
    const problems = [...e.problems];
    if (app && patch && app.sfo.tid !== patch.sfo.tid) problems.push(`Гра ${app.sfo.tid}, а оновлення — ${patch.sfo.tid}: це різні ігри.`);
    if (e.repatch && app && e.repatch.tid !== app.sfo.tid) problems.push(`Тека перекладу для ${e.repatch.tid}, а гра — ${app.sfo.tid}.`);
    if (!app && patch) problems.push("Потрібна й тека самої гри, не лише оновлення: файли, яких немає в оновленні, беруться з гри.");
    return { app, patch, problems, tid: app?.sfo.tid ?? null, appVer: (patch ?? app)?.sfo.appVer ?? null };
  };
  const tids = editions.map((e) => editionOf(e).tid);
  const duplicate = tids.some((t, i) => t && tids.indexOf(t) !== i);
  const editionsReady =
    !duplicate && editions.every((e) => e.repatch && e.region && editionOf(e).app && editionOf(e).problems.length === 0 && /^\d\d\.\d\d$/.test(editionOf(e).appVer ?? ""));

  const build = async () => {
    resetBuild();
    const request: Edition[] = editions.map((e) => {
      const { app, patch, tid, appVer } = editionOf(e);
      return {
        tid: tid!,
        app_ver: appVer!,
        region: e.region as Region,
        repatch: [...e.repatch!.folder.files].sort(([a], [b]) => (a < b ? -1 : 1)),
        app: app!.folder.files,
        patch: patch?.folder.files ?? new Map(),
      };
    });
    setBuilding({ label: "Готуємо", done: 0, total: 1 });
    const job = buildPackage({ editions: request, maxBytes: MAX_PATCH_BYTES }, setBuilding);
    cancelBuild.current = job.cancel;
    try {
      const result: BuildResult = await job.result;
      setBuilt({
        blob: result.zip ? new Blob([result.zip as Uint8Array<ArrayBuffer>], { type: "application/zip" }) : new Blob(),
        sha256: result.sha256,
        manifest: result.manifest,
        issues: result.issues,
        skipped: result.skipped,
      });
    } catch (e) {
      setBuildError(e instanceof Error ? e.message : String(e));
    } finally {
      setBuilding(null);
      cancelBuild.current = null;
    }
  };

  const pickPackage = async (file: File) => {
    resetBuild();
    setBuilding({ label: "Перевіряємо пакет", done: 0, total: 1 });
    const check = await checkPackageFile(file);
    setBuilding(null);
    setBuilt({ blob: file, sha256: check.sha256, manifest: check.manifest ?? { format: 1, variants: [] }, issues: check.issues, skipped: [] });
  };

  // --- pictures

  const picture = async (made: Promise<Made>, check: (blob: Blob) => Promise<{ issues: Issue[]; sha256: string }>): Promise<Picture | null> => {
    try {
      const m = await made;
      setPictureError(null);
      return { ...m, ...(await check(m.blob)) };
    } catch (e) {
      setPictureError(e instanceof Error ? e.message : String(e));
      return null;
    }
  };
  const pickIcon = async (file: Blob) => setIcon(await picture(makeIcon(file), (b) => checkPicture("icon", b)));
  const pickBannerSource = async (file: Blob, top: number | null = null) => {
    try {
      const max = await bannerRange(file);
      const y = top ?? Math.floor(max / 2);
      setBannerSource({ file, top: y, max });
      setBanner(await picture(makeBanner(file, y), (b) => checkPicture("banner", b)));
    } catch (e) {
      setPictureError(e instanceof Error ? e.message : String(e));
    }
  };
  const moveBanner = async (top: number) => {
    if (!bannerSource) return;
    setBannerSource({ ...bannerSource, top });
    setBanner(await picture(makeBanner(bannerSource.file, top), (b) => checkPicture("banner", b)));
  };
  const addShots = async (files: File[]) => {
    const picked = files.slice(0, MAX_SHOTS - shots.length).map((file) => ({ key: crypto.randomUUID(), file }));
    setShots((old) => [...old, ...picked.map(({ key }) => ({ key, picture: null, error: null, caption: "" }))]);
    for (const p of picked) {
      try {
        const m = await makeShot(p.file);
        const check = await checkPicture("shot", m.blob);
        setShots((old) => old.map((s) => (s.key === p.key ? { ...s, picture: { ...m, ...check } } : s)));
      } catch (e) {
        setShots((old) => old.map((s) => (s.key === p.key ? { ...s, error: e instanceof Error ? e.message : String(e) } : s)));
      }
    }
  };
  const moveShot = (i: number, by: number) =>
    setShots((old) => {
      const next = [...old];
      [next[i], next[i + by]] = [next[i + by], next[i]];
      return next;
    });
  const pickWeb = async (file: Blob) => setWeb(await picture(makeWebImage(file), checkWebPicture));

  const shotIssues: Issue[] = shots.flatMap((s, i) => [
    ...(s.error ? [{ level: "error" as const, code: "SHOT", message: `Скріншот ${i + 1}: ${s.error}` }] : []),
    ...(s.picture?.issues ?? []).map((issue) => ({ ...issue, message: issue.message.replace(/^Скріншот/, `Скріншот ${i + 1}`) })),
    ...(captionProblem(s.caption.trim()) ? [{ level: "error" as const, code: "CAPTION", message: `Скріншот ${i + 1}: ${captionProblem(s.caption.trim())}` }] : []),
  ]);
  const pictureIssues: Issue[] = [...(icon?.issues ?? []), ...(banner?.issues ?? []), ...(web?.issues ?? []), ...shotIssues];
  const packageIssues: Issue[] = built?.issues ?? [];
  const issues = [...packageIssues, ...pictureIssues];
  const hasErrors = issues.some((i) => i.level === "error");
  const packageReady = vpk ? vpkUrl.trim() !== "" && !vpkProblem : !!built && built.blob.size > 0 && built.manifest.variants.length > 0;
  const filesReady = packageReady && !!icon && !!banner && shots.every((s) => s.picture) && !hasErrors;

  // --- the form

  const change = (field: keyof MetaFields, value: string) => {
    setMeta((old) => ({ ...old, [field]: value }));
    setErrors((old) => old.filter((e) => e.field !== field));
  };

  const cleanMeta = (): SubmissionMeta => ({
    ...meta,
    authors_url: meta.authors_url || null,
    changelog: meta.changelog || null,
    text_pct: meta.text_pct === "" ? null : Number(meta.text_pct),
    textures_pct: meta.textures_pct === "" ? null : Number(meta.textures_pct),
    voice,
    hint: meta.hint.trim() || null,
  });

  // The games as the package lists them; the region the author chose (a package from the script
  // carries its own).
  const variants = (): SubmissionVariant[] =>
    vpk || !built
      ? []
      : built.manifest.variants.map((v) => ({
          tid: v.tid,
          app_ver: v.app_ver,
          region: (source === "folders" ? editions.find((e) => editionOf(e).tid === v.tid)?.region : null) || v.region,
        }) as SubmissionVariant);

  const toSend = () => {
    if ((!vpk && !built) || !icon || !banner) return null;
    return {
      ...(mode === "update" ? { kind: "update" as const, slug: target } : {}),
      meta: cleanMeta(),
      email,
      format,
      vpk_url: vpk ? vpkUrl.trim() : null,
      variants: variants(),
      files: {
        ...(vpk || !built ? {} : { patch: { size: built.blob.size, sha256: built.sha256 } }),
        icon: { size: icon.blob.size, sha256: icon.sha256 },
        banner: { size: banner.blob.size, sha256: banner.sha256 },
      },
      shots: shots.map((s) => ({ size: s.picture!.blob.size, sha256: s.picture!.sha256, caption: s.caption.trim() || null })),
      web: web ? { size: web.blob.size, sha256: web.sha256 } : null,
    };
  };

  const toStep4 = () => {
    const found = checkForm({ ...toSend(), agree: true }).errors;
    if (current && meta.version.trim() === current.version) found.push({ field: "version", message: `Версія ${current.version} уже в каталозі. Вкажіть нову.` });
    setErrors(found);
    if (found.length === 0) setStep(4);
  };

  return (
    <main className="page page--narrow">
      <h1>{mode === "update" ? "Оновити переклад" : "Додати переклад"}</h1>
      <p className="lead">
        Переклади ігор для PS Vita (rePatch) або власні українські homebrew-програми у VPK за посиланням. Сайт сам підготує й перевірить файли,
        потім заявку перегляне модератор, зазвичай протягом доби.
      </p>

      <ol className="steps" aria-label="Кроки">
        {STEPS.map((title, i) => (
          <li key={title} className={i + 1 <= step ? "steps__item steps__item--done" : "steps__item"} aria-current={i + 1 === step ? "step" : undefined}>
            <span className="steps__bar" />
            <span>
              {i + 1}. {title}
            </span>
          </li>
        ))}
      </ol>

      {step === 1 && (
        <section className="box">
          <div className="segmented mode-switch" aria-label="Що надсилаєте">
            <button type="button" aria-pressed={mode === "new"} onClick={() => setMode("new")}>
              Новий переклад
            </button>
            <button type="button" aria-pressed={mode === "update"} onClick={() => setMode("update")}>
              Оновлення мого перекладу
            </button>
          </div>
          {mode === "update" && (
            <div className="form update-target">
              <Field label="Переклад *">
                <select
                  value={target}
                  onChange={(e) => {
                    setTarget(e.target.value);
                    setOwnerConfirmed(false); // another translation: its owner proves it again
                  }}
                  disabled={!catalog}
                >
                  <option value="">{catalog ? "— виберіть —" : "Завантажуємо каталог…"}</option>
                  {catalog?.map((t) => (
                    <option key={t.slug} value={t.slug}>
                      {t.title} · v{t.version}
                    </option>
                  ))}
                </select>
              </Field>
              {current && (
                <OwnerCheck key={current.slug} api={api} slug={current.slug} email={email} onEmail={setEmail} confirmed={ownerConfirmed} onConfirmed={() => setOwnerConfirmed(true)} onContact={onContact} />
              )}
              <p className="small muted">
                Оновлення замінить файли перекладу, іконку, банер і опис. Видання гри, яких немає в новому пакеті, зникнуть з каталогу. Переклади,
                додані до сайту вручну, так не оновити — напишіть мені.
              </p>
            </div>
          )}
          <h2>Що знадобиться</h2>
          <ul className="rules">
            <Rule ok>
              Ваша тека перекладу, як на консолі: <span className="mono">ux0:rePatch/&lt;Title ID&gt;/…</span> — лише змінені й нові файли гри
            </Rule>
            <Rule ok>
              Та сама гра, <b>розшифрована</b>, скопійована з консолі (і її оновлення, якщо переклад зроблено під нього). Гра нікуди не
              вивантажується: сайт лише порівнює з нею ваші файли й надсилає різницю
            </Rule>
            <Rule ok>Браузер Chrome, Edge або Firefox на комп'ютері: для великих ігор потрібно кілька ГБ пам'яті</Rule>
            <Rule>Заборонено: цілі файли гри замість перекладу, модулі й програми (SELF, SUPRX, SKPRX, VPK, PKG). Зміни в eboot.bin модератор перевіряє окремо</Rule>
            <Rule ok>Іконку й банер сайт зробить з картинок самої гри; скріншоти й обкладинка — за бажанням</Rule>
          </ul>
          <p>
            Покроково, з картинками: <Link href="/translators#upload" className="strong">як підготувати й надіслати переклад</Link>.
          </p>
          <h2>Програма у VPK за посиланням</h2>
          <ul className="rules">
            <Rule ok>
              Власна homebrew-гра чи програма українською: замість файлів — <b>пряме посилання</b> на VPK (до 1 ГБ) на вашому сервері, напр. GitHub
              Releases. Файл лишається у вас, застосунок отримує його через Hub
            </Rule>
            <Rule ok>Посилання має одразу віддавати файл. Не змінюйте файл за ним після публікації: для нової версії надішліть оновлення</Rule>
          </ul>
          <p className="small muted">
            Перекладаєте з ШІ? Є <Link href="/translators">скіли для агента</Link>: від дампу гри до готового rePatch.
          </p>
          <div className="box__actions box__actions--end">
            <button type="button" className="button" disabled={!gate?.open || (mode === "update" && (!current || !ownerConfirmed))} onClick={() => setStep(2)}>
              {gate === null ? "Перевіряємо…" : "Далі"}
            </button>
          </div>
        </section>
      )}

      {step === 2 && (
        <section className="box">
          <h2>Файли</h2>
          <div className="segmented mode-switch" aria-label="Що надсилаєте">
            <button type="button" aria-pressed={!vpk} disabled={mode === "update"} onClick={() => setFormat("patch")}>
              Переклад гри
            </button>
            <button type="button" aria-pressed={vpk} disabled={mode === "update"} onClick={() => setFormat("vpk")}>
              Програма VPK за посиланням
            </button>
          </div>

          {vpk ? (
            <div className="form vpk-link">
              <Field
                label="Пряме посилання на VPK *"
                hint="Посилання, що одразу завантажує .vpk: GitHub Releases, свій сервер. Сторінки Google Drive, Mega, Dropbox не підійдуть. Сервер перевіримо під час відправки."
                error={vpkProblem ?? errorOf(errors, "vpk_url")}
              >
                <input
                  className="mono"
                  type="url"
                  value={vpkUrl}
                  placeholder="https://github.com/…/releases/download/v1.0/game.vpk"
                  maxLength={1000}
                  onChange={(e) => {
                    setVpkUrl(e.target.value);
                    setErrors((old) => old.filter((x) => x.field !== "vpk_url"));
                  }}
                />
              </Field>
              <p className="small muted">
                Title ID і контрольну суму прочитає автоматична перевірка. Якщо файл за посиланням зміниться або посилання зламається, програму на
                час буде прибрано з каталогу.
              </p>
            </div>
          ) : (
            <>
              <div className="segmented mode-switch" aria-label="Звідки пакет">
                <button type="button" aria-pressed={source === "folders"} onClick={() => { setSource("folders"); resetBuild(); }}>
                  Зібрати з тек
                </button>
                <button type="button" aria-pressed={source === "package"} onClick={() => { setSource("package"); resetBuild(); }}>
                  Готовий пакет (скрипт)
                </button>
              </div>

              {source === "folders" ? (
                <>
                  {editions.map((e, i) => (
                    <EditionCard
                      key={e.key}
                      index={i}
                      edition={e}
                      info={editionOf(e)}
                      duplicate={!!editionOf(e).tid && tids.filter((t) => t === editionOf(e).tid).length > 1}
                      onFolders={(folders) => void addFolders(e.key, folders)}
                      onRegion={(region) => {
                        resetBuild();
                        setEditions((old) => old.map((x) => (x.key === e.key ? { ...x, region } : x)));
                      }}
                      onClearGames={() => {
                        resetBuild();
                        setEditions((old) => old.map((x) => (x.key === e.key ? { ...x, games: [], problems: [] } : x)));
                      }}
                      onRemove={
                        editions.length > 1
                          ? () => {
                              resetBuild();
                              setEditions((old) => old.filter((x) => x.key !== e.key));
                            }
                          : undefined
                      }
                    />
                  ))}
                  {editions.length < 8 && (
                    <button type="button" className="button button--ghost" onClick={() => { resetBuild(); setEditions((old) => [...old, newEdition()]); }}>
                      Додати ще одне видання гри
                    </button>
                  )}
                  <p className="small muted">
                    Видання — та сама гра іншого регіону (EU, US…) зі своїм Title ID. Переклад для кожного видання робиться з його власних файлів.
                  </p>
                  <div className="box__actions">
                    <button type="button" className="button" disabled={!editionsReady || !!building} onClick={() => void build()}>
                      {built ? "Зібрати ще раз" : "Зібрати пакет"}
                    </button>
                  </div>
                </>
              ) : (
                <>
                  <p className="small muted">
                    Пакет з <span className="mono">tools/make-vita-variant.py --package</span>: zip з manifest.json і дельтами. Для тих, хто вже збирав
                    переклад скриптом.
                  </p>
                  <div className="drops">
                    <Drop label={`Пакет ZIP · до ${mb(MAX_PATCH_BYTES).replace(",0", "")}`} accept=".zip,application/zip" picked={built?.blob instanceof File ? built.blob : undefined} onPick={(f) => void pickPackage(f)} wide />
                  </div>
                </>
              )}

              {building && <BuildBar progress={building} onCancel={resetBuild} />}
              {buildError && (
                <div className="notice notice--error">
                  <p>Не вдалося зібрати пакет: {buildError}</p>
                </div>
              )}
              {built && <PackageReport built={built} />}
            </>
          )}

          <h2>Картинки</h2>
          <div className="drops">
            <Drop label="Іконка 128×128" accept="image/png,image/jpeg" picked={undefined} onPick={(f) => void pickIcon(f)}>
              {icon ? <img src={icon.url} width={64} height={64} alt="Іконка" className="game-icon" /> : <span className="small muted">Будь-яка квадратна картинка, напр. sce_sys/icon0.png гри</span>}
            </Drop>
            <Drop label="Банер 960×150" accept="image/png,image/jpeg" picked={undefined} onPick={(f) => void pickBannerSource(f)}>
              {banner ? <img src={banner.url} alt="Банер" className="drop__banner" /> : <span className="small muted">Широка картинка, напр. sce_sys/pic0.png гри: сайт виріже смугу</span>}
            </Drop>
            <Drop label="Обкладинка для сайту · необов'язково" accept="image/jpeg,image/png" picked={undefined} onPick={(f) => void pickWeb(f)}>
              {web ? <img src={web.url} alt="Обкладинка" className="drop__cover" /> : <span className="small muted">Обкладинка коробки гри, JPEG або PNG від 300 px</span>}
            </Drop>
          </div>
          {bannerSource && bannerSource.max > 0 && (
            <label className="field banner-slider">
              <span className="small muted">Яку частину картинки взяти на банер</span>
              <input type="range" min={0} max={bannerSource.max} value={bannerSource.top} onChange={(e) => void moveBanner(Number(e.target.value))} />
            </label>
          )}
          {web && (
            <button type="button" className="link-like small drop__clear" onClick={() => setWeb(null)}>
              Прибрати обкладинку
            </button>
          )}
          {pictureError && <p className="field__error">{pictureError}</p>}

          <fieldset className="shot-picks">
            <legend>
              Скріншоти <span className="muted">· необов'язково, до {MAX_SHOTS}</span>
            </legend>
            <p className="small muted">
              Знімки екрана з консолі (PS + START зберігає їх у <span className="mono">ux0:picture/SCREENSHOT</span>), 960×544. Перший — той, де переклад
              видно найкраще. Застосунок показує їх у тому ж порядку.
            </p>
            {shots.length > 0 && (
              <ol className="shot-picks__list">
                {shots.map((s, i) => (
                  <li key={s.key} className="shot-picks__item">
                    {s.picture ? <img src={s.picture.url} alt={`Скріншот ${i + 1}`} className="shot-picks__img" /> : <div className="shot-picks__img" />}
                    <div className="shot-picks__side">
                      <span className="small strong">Скріншот {i + 1}</span>
                      <input
                        className="shot-picks__caption"
                        value={s.caption}
                        maxLength={MAX_CAPTION}
                        placeholder="Підпис, напр. Головне меню: «НОВА ГРА»"
                        onChange={(e) => setShots((old) => old.map((x) => (x.key === s.key ? { ...x, caption: e.target.value } : x)))}
                      />
                      <div className="shot-picks__actions">
                        <button type="button" className="button button--ghost button--small" disabled={i === 0} onClick={() => moveShot(i, -1)} aria-label="Вище">
                          ↑
                        </button>
                        <button type="button" className="button button--ghost button--small" disabled={i === shots.length - 1} onClick={() => moveShot(i, 1)} aria-label="Нижче">
                          ↓
                        </button>
                        <button type="button" className="button button--ghost button--small" onClick={() => setShots((old) => old.filter((x) => x.key !== s.key))}>
                          Прибрати
                        </button>
                      </div>
                    </div>
                  </li>
                ))}
              </ol>
            )}
            {shots.length < MAX_SHOTS && (
              <label className="button button--ghost shot-picks__add">
                Додати скріншоти
                <input
                  type="file"
                  accept="image/png,image/jpeg"
                  multiple
                  className="visually-hidden"
                  onChange={(e) => {
                    void addShots([...(e.target.files ?? [])]);
                    e.target.value = "";
                  }}
                />
              </label>
            )}
          </fieldset>

          {pictureIssues.length > 0 && (
            <div className="report">
              {pictureIssues.map((issue, i) => (
                <ReportLine key={i} level={issue.level}>
                  {issue.message}
                </ReportLine>
              ))}
            </div>
          )}

          {hasErrors && (
            <p className="small">
              Не розумієте, що не так?{" "}
              <button type="button" className="link-button" onClick={() => onContact({ title: "Допомога з перекладом", text: "Напишіть мені, що саме не виходить, і додайте текст помилки." })}>
                Напишіть мені
              </button>
            </p>
          )}
          <div className="box__actions">
            <button type="button" className="button button--ghost" onClick={() => setStep(1)}>
              Назад
            </button>
            <button type="button" className="button" disabled={!filesReady || !!building} onClick={() => setStep(3)}>
              Далі
            </button>
          </div>
        </section>
      )}

      {step === 3 && (
        <section className="box box--split">
          <div className="form">
            <h2>Інформація про переклад</h2>
            <Field label="Назва гри *" hint="Оригінальна назва латиницею" error={errorOf(errors, "title")}>
              <input value={meta.title} maxLength={80} onChange={(e) => change("title", e.target.value)} />
            </Field>
            <div className="form__pair">
              <Field label="Версія перекладу *" error={errorOf(errors, "version")}>
                <input className="mono" value={meta.version} maxLength={16} onChange={(e) => change("version", e.target.value)} />
              </Field>
              <Field label="Автори *" error={errorOf(errors, "authors")}>
                <input value={meta.authors} maxLength={120} onChange={(e) => change("authors", e.target.value)} />
              </Field>
              <Field label="Текст, %" error={errorOf(errors, "text_pct")}>
                <input type="number" min={0} max={100} value={meta.text_pct} onChange={(e) => change("text_pct", e.target.value)} />
              </Field>
              <Field label="Текстури, %" error={errorOf(errors, "textures_pct")}>
                <input type="number" min={0} max={100} value={meta.textures_pct} onChange={(e) => change("textures_pct", e.target.value)} />
              </Field>
            </div>
            {!vpk && (
              <label className="check">
                <input type="checkbox" checked={voice} onChange={(e) => setVoice(e.target.checked)} />
                Є українське озвучення
              </label>
            )}
            <Field label="Посилання на авторів (https)" error={errorOf(errors, "authors_url")}>
              <input type="url" placeholder="https://t.me/…" value={meta.authors_url} maxLength={200} onChange={(e) => change("authors_url", e.target.value)} />
            </Field>
            <Field label="Опис *" error={errorOf(errors, "description")}>
              <textarea rows={4} placeholder="Що перекладено, особливості, подяки" maxLength={2000} value={meta.description} onChange={(e) => change("description", e.target.value)} />
            </Field>
            <Field label="Що нового">
              <textarea rows={2} placeholder="Один пункт на рядок" maxLength={2000} value={meta.changelog} onChange={(e) => change("changelog", e.target.value)} />
            </Field>
            {!vpk && (
              <Field
                label="Підказка після встановлення"
                hint={`Застосунок покаже її на консолі, коли переклад встановиться. До ${MAX_HINT} символів.`}
                error={errorOf(errors, "hint") ?? (meta.hint.trim() ? (hintProblem(meta.hint.trim()) ?? undefined) : undefined)}
              >
                <input value={meta.hint} maxLength={MAX_HINT} placeholder="У налаштуваннях гри виберіть мову English" onChange={(e) => change("hint", e.target.value)} />
              </Field>
            )}
            <Field
              label="Email для статусу заявки *"
              hint={
                mode === "update" && ownerConfirmed
                  ? "Пошта власника, підтверджена на першому кроці."
                  : "Після публікації стане поштою власника: з неї надсилатимете оновлення. Ніде не показується. Лист може потрапити в спам."
              }
              error={errorOf(errors, "email")}
            >
              <input
                type="email"
                placeholder="you@example.com"
                value={email}
                maxLength={254}
                readOnly={mode === "update" && ownerConfirmed}
                onChange={(e) => {
                  setEmail(e.target.value);
                  setErrors((old) => old.filter((x) => x.field !== "email"));
                }}
              />
            </Field>
          </div>
          <aside className="preview">
            <div className="small muted strong-caps">ТАК ВИГЛЯДАТИМЕ В КАТАЛОЗІ</div>
            <div className="card">
              <div className="card__top">
                {icon ? <img src={icon.url} width={64} height={64} alt="" className="game-icon" /> : <div className="game-icon" />}
                <div className="card__title">
                  <div className="strong">{meta.title || "Назва гри"}</div>
                  <div className="small muted">{meta.authors || "Автори"}</div>
                </div>
              </div>
              <div className="chips">
                <span className="chip chip--mono">v{meta.version}</span>
                {vpk && <span className="chip">VPK</span>}
                {voice && !vpk && <span className="chip">Озвучення</span>}
                {[...new Set(variants().map((v) => v.region))].map((r) => (
                  <span key={r} className="chip">
                    {regionLabel(r)}
                  </span>
                ))}
              </div>
            </div>
          </aside>
          <div className="box__actions box__actions--full">
            <button type="button" className="button button--ghost" onClick={() => setStep(2)}>
              Назад
            </button>
            <button type="button" className="button" onClick={toStep4}>
              Далі
            </button>
          </div>
        </section>
      )}

      {step === 4 && gate && (
        <Send
          api={api}
          siteKey={gate.turnstile}
          files={[
            ["icon", icon!.blob],
            ["banner", banner!.blob],
            ...(web ? [["web", web.blob] as [UploadPart, Blob]] : []),
            ...shots.map((s, i): [UploadPart, Blob] => [`shot${i + 1}` as UploadPart, s.picture!.blob]),
            ...(vpk || !built ? [] : [["patch", built.blob] as [UploadPart, Blob]]),
          ]}
          body={toSend()!}
          onBack={() => setStep(3)}
          onOwnerLost={() => {
            setOwnerConfirmed(false);
            setStep(1);
          }}
          onContact={onContact}
        />
      )}
    </main>
  );
}

function EditionCard({
  index,
  edition,
  info,
  duplicate,
  onFolders,
  onRegion,
  onClearGames,
  onRemove,
}: {
  index: number;
  edition: EditionPick;
  info: { app: GameFolder | null; patch: GameFolder | null; problems: string[]; tid: string | null; appVer: string | null };
  duplicate: boolean;
  onFolders: (folders: PickedFolder[]) => void;
  onRegion: (region: Region) => void;
  onClearGames: () => void;
  onRemove?: () => void;
}) {
  const problems = [...info.problems, ...(duplicate ? [`Видання ${info.tid} вибрано двічі.`] : [])];
  return (
    <fieldset className="edition">
      <legend>
        Видання {index + 1}
        {info.tid && (
          <span className="mono small muted">
            {" "}
            · {info.tid} · v{info.appVer}
          </span>
        )}
      </legend>
      <div className="drops">
        <FolderDrop label="1. Тека перекладу" hint="ux0:rePatch/<Title ID> з вашими файлами" onFolders={onFolders}>
          {edition.repatch && (
            <span className="small">
              ✓ <span className="mono">{edition.repatch.tid}</span> · {edition.repatch.folder.files.size} файлів
            </span>
          )}
        </FolderDrop>
        <FolderDrop label="2. Тека гри (розшифрована)" hint="ux0:app/<Title ID>, і окремо ux0:patch/<Title ID>, якщо є оновлення" multiple onFolders={onFolders}>
          {info.app && (
            <span className="small">
              ✓ {info.app.sfo.title} · <span className="mono">{info.app.sfo.tid} v{info.app.sfo.appVer}</span>
            </span>
          )}
          {info.patch && (
            <span className="small">
              ✓ оновлення · <span className="mono">v{info.patch.sfo.appVer}</span>
            </span>
          )}
        </FolderDrop>
      </div>
      {info.app && !info.patch && (
        <p className="small muted">
          Без оновлення переклад стане лише на гру v{info.app.sfo.appVer}. Якщо на консолі гра оновлена, додайте й теку оновлення (ux0:patch/{info.app.sfo.tid}).
        </p>
      )}
      <div className="edition__row">
        <label>
          <span className="small muted">Регіон </span>
          <select value={edition.region} onChange={(e) => onRegion(e.target.value as Region)}>
            <option value="">— регіон —</option>
            {REGIONS.map((r) => (
              <option key={r} value={r}>
                {regionLabel(r)}
              </option>
            ))}
          </select>
        </label>
        {edition.games.length > 0 && (
          <button type="button" className="link-like small" onClick={onClearGames}>
            Вибрати гру заново
          </button>
        )}
        {onRemove && (
          <button type="button" className="link-like small" onClick={onRemove}>
            Прибрати видання
          </button>
        )}
      </div>
      {problems.length > 0 && (
        <div className="report">
          {problems.map((p, i) => (
            <ReportLine key={i} level="error">
              {p}
            </ReportLine>
          ))}
        </div>
      )}
    </fieldset>
  );
}

function FolderDrop({ label, hint, multiple = false, onFolders, children }: { label: string; hint: string; multiple?: boolean; onFolders: (folders: PickedFolder[]) => void; children?: ReactNode }) {
  const [over, setOver] = useState(false);
  // <input webkitdirectory> picks one folder at a time; dropping takes several at once.
  const directory = { webkitdirectory: "", directory: "" } as Record<string, string>;
  return (
    <label
      className={`drop${over ? " drop--over" : ""}`}
      onDragOver={(e) => {
        e.preventDefault();
        setOver(true);
      }}
      onDragLeave={() => setOver(false)}
      onDrop={(e) => {
        e.preventDefault();
        setOver(false);
        void fromDrop(e.dataTransfer.items).then((folders) => folders.length > 0 && onFolders(folders));
      }}
    >
      <span className="drop__label">{label}</span>
      {children}
      <span className="small muted">{hint}</span>
      <span className="mono small drop__name">{multiple ? "Перетягніть теки або натисніть" : "Перетягніть теку або натисніть"}</span>
      <input
        type="file"
        className="visually-hidden"
        {...directory}
        onChange={(e) => {
          const folder = e.target.files ? fromFileList(e.target.files) : null;
          if (folder) onFolders([folder]);
          e.target.value = "";
        }}
      />
    </label>
  );
}

function BuildBar({ progress, onCancel }: { progress: BuildProgress; onCancel: () => void }) {
  const pct = progress.total > 0 ? Math.min(100, Math.round((progress.done / progress.total) * 100)) : 0;
  return (
    <div className="progress">
      <div className="progress__label small">
        <span className="muted">{progress.label}</span>
        <span>{pct}%</span>
      </div>
      <div className="progress__track">
        <div className="progress__bar" style={{ width: `${pct}%` }} />
      </div>
      <p className="small muted">
        Велика гра — кілька хвилин. Не закривайте вкладку.{" "}
        <button type="button" className="link-like small" onClick={onCancel}>
          Скасувати
        </button>
      </p>
    </div>
  );
}

function PackageReport({ built }: { built: Built }) {
  const errors = built.issues.filter((i) => i.level === "error");
  const files = built.manifest.variants.flatMap((v) => v.files);
  const result = files.reduce((n, f) => n + f.dst.size, 0);
  return (
    <div className="report">
      <div className="report__head">
        <span>Пакет перекладу</span>
        <span className={errors.length > 0 ? "bad" : "good"}>{errors.length > 0 ? `${errors.length} помилки` : "Можна відправляти"}</span>
      </div>
      {errors.length === 0 && built.blob.size > 0 && (
        <ReportLine level="ok">
          {mb(built.blob.size)} замість {mb(result)} файлів гри: {files.filter((f) => f.kind === "delta").length} змінених, {files.filter((f) => f.kind === "new").length} нових
        </ReportLine>
      )}
      {built.manifest.variants.map((v) => (
        <ReportLine key={`${v.tid}${v.app_ver}`} level="info">
          <span className="mono">
            {v.tid} v{v.app_ver}
          </span>
          : {v.files.map((f) => `${f.kind === "delta" ? "Δ" : "+"} ${f.path}`).join(", ")}
        </ReportLine>
      ))}
      {built.skipped.length > 0 && (
        <ReportLine level="info">Такі самі, як у грі, тож не потрібні: {built.skipped.slice(0, 8).join(", ")}{built.skipped.length > 8 ? ` і ще ${built.skipped.length - 8}` : ""}</ReportLine>
      )}
      {built.issues.map((issue, i) => (
        <ReportLine key={i} level={issue.level}>
          {issue.message}
        </ReportLine>
      ))}
      <ReportLine level="info">Після відправки пакет ще раз перевірить сервер, потім модератор встановить переклад на консолі</ReportLine>
    </div>
  );
}

function Send({
  api,
  siteKey,
  files,
  body,
  onBack,
  onOwnerLost,
  onContact,
}: {
  api: string;
  siteKey: string;
  files: [UploadPart, Blob][]; // in the order they are sent: the small ones first
  body: Omit<NewSubmission, "turnstile" | "agree">;
  onBack: () => void;
  onOwnerLost: () => void; // the confirmed code ran out before the update was sent
  onContact: (reason: ContactReason) => void;
}) {
  const [token, setToken] = useState("");
  const [agree, setAgree] = useState(false);
  const [sent, setSent] = useState(0);
  const [busy, setBusy] = useState(false);
  const [done, setDone] = useState<{ id: string } | null>(null);
  const [problems, setProblems] = useState<Issue[]>([]);
  const turnstileKey = useRef(0);
  const total = files.reduce((n, [, file]) => n + file.size, 0);

  const send = async () => {
    setBusy(true);
    setProblems([]);
    try {
      const created = await createSubmission(api, { ...body, turnstile: token, agree });
      let before = 0;
      for (const [part, file] of files) {
        const offset = before;
        await uploadPart(api, created.id, created.token, part, file, (n) => setSent(offset + n));
        before += file.size;
      }
      setSent(total);
      await finalizeSubmission(api, created.id, created.token);
      setDone({ id: created.id });
    } catch (e) {
      if (e instanceof ApiError && ["CHECK_FAILED", "BAD_LINK", "LINK_TOO_BIG", "LINK_TOO_SMALL", "KIND_MISMATCH"].includes(e.code)) {
        setProblems([{ level: "error", code: e.code, message: e.message }]);
      }
      onContact(failure(e));
      if (e instanceof ApiError && e.code === "OWNER_NOT_CONFIRMED") onOwnerLost();
      // A Turnstile token works once: a new try needs a new widget.
      turnstileKey.current++;
      setToken("");
      setSent(0);
    } finally {
      setBusy(false);
    }
  };

  if (done) {
    return (
      <section className="box">
        <h2>Відправка</h2>
        <Progress sent={total} total={total} />
        <div className="success">
          <div className="strong">Заявку прийнято. Перевірка триває кілька хвилин.</div>
          <p className="muted">
            Посилання на статус ми надіслали на email, а заявка вже є в «Моїх заявках» у цьому браузері. Оновлення перекладу надсилайте з цієї ж
            пошти: на неї прийде код підтвердження.
          </p>
          <Link href={`/submission/${done.id}`} className="strong">
            Перейти до статусу заявки →
          </Link>
        </div>
      </section>
    );
  }

  return (
    <section className="box">
      <h2>Відправка</h2>
      <Turnstile key={turnstileKey.current} siteKey={siteKey} onToken={setToken} />
      <label className="check">
        <input type="checkbox" checked={agree} onChange={(e) => setAgree(e.target.checked)} />
        {body.format === "vpk"
          ? "Я автор цієї програми або маю дозвіл її публікувати. Це не комерційна гра."
          : "Я автор перекладу або маю дозвіл його публікувати. У пакеті лише мій переклад, а не файли гри."}
      </label>
      {busy && <Progress sent={sent} total={total} />}
      {problems.length > 0 && (
        <div className="notice notice--error">
          {problems.map((p, i) => (
            <p key={i}>{p.message}</p>
          ))}
        </div>
      )}
      <div className="box__actions">
        <button type="button" className="button button--ghost" disabled={busy} onClick={onBack}>
          Назад
        </button>
        <button type="button" className="button" disabled={busy || !agree || !token} onClick={send}>
          {busy ? "Відправляємо…" : "Відправити заявку"}
        </button>
      </div>
    </section>
  );
}

function Progress({ sent, total }: { sent: number; total: number }) {
  return (
    <div className="progress">
      <div className="progress__label small">
        <span className="muted">Завантажено</span>
        <span>
          {mb(sent)} / {mb(total)}
        </span>
      </div>
      <div className="progress__track">
        <div className="progress__bar" style={{ width: `${Math.round((sent / Math.max(total, 1)) * 100)}%` }} />
      </div>
    </div>
  );
}

function Rule({ ok = false, children }: { ok?: boolean; children: ReactNode }) {
  return (
    <li className="rule">
      <Mark level={ok ? "ok" : "error"} />
      <span>{children}</span>
    </li>
  );
}

function ReportLine({ level, children }: { level: "ok" | "info" | Issue["level"]; children: ReactNode }) {
  return (
    <div className="report__line">
      <Mark level={level} />
      <span>{children}</span>
    </div>
  );
}

function Mark({ level }: { level: "ok" | "info" | "warning" | "error" }) {
  if (level === "error") {
    return (
      <svg width="18" height="18" viewBox="0 0 18 18" fill="none" stroke="#f87171" strokeWidth="2.2" role="img" aria-label="Помилка" className="mark">
        <circle cx="9" cy="9" r="7" />
        <path d="M6.5 6.5l5 5M11.5 6.5l-5 5" />
      </svg>
    );
  }
  if (level === "info") {
    return (
      <svg width="18" height="18" viewBox="0 0 18 18" fill="none" stroke="#8b93a1" strokeWidth="2" role="img" aria-label="Інфо" className="mark">
        <circle cx="9" cy="9" r="7" />
        <path d="M9 8v4.5M9 5.5v.01" />
      </svg>
    );
  }
  if (level === "warning") {
    return (
      <svg width="18" height="18" viewBox="0 0 18 18" fill="none" stroke="#facc15" strokeWidth="2.2" role="img" aria-label="Увага" className="mark">
        <path d="M9 3l7 12H2z" />
        <path d="M9 8v3" />
      </svg>
    );
  }
  return (
    <svg width="18" height="18" viewBox="0 0 18 18" fill="none" stroke="#60a5fa" strokeWidth="2.2" role="img" aria-label="OK" className="mark">
      <path d="M4 9l3 3 7-7" />
    </svg>
  );
}

function Drop({ label, accept, picked, onPick, wide = false, children }: { label: string; accept: string; picked?: File; onPick: (file: File) => void; wide?: boolean; children?: ReactNode }) {
  const [over, setOver] = useState(false);
  return (
    <label
      className={`drop${picked ? " drop--picked" : ""}${over ? " drop--over" : ""}${wide ? " drop--wide" : ""}`}
      onDragOver={(e) => {
        e.preventDefault();
        setOver(true);
      }}
      onDragLeave={() => setOver(false)}
      onDrop={(e) => {
        e.preventDefault();
        setOver(false);
        const file = e.dataTransfer.files[0];
        if (file) onPick(file);
      }}
    >
      <span className="drop__label">{label}</span>
      {children}
      <span className="mono small drop__name">{picked ? picked.name : "Перетягніть файл або натисніть"}</span>
      <input
        type="file"
        accept={accept}
        className="visually-hidden"
        onChange={(e) => {
          if (e.target.files?.[0]) onPick(e.target.files[0]);
          e.target.value = "";
        }}
      />
    </label>
  );
}

function OwnerCheck({
  api,
  slug,
  email,
  onEmail,
  confirmed,
  onConfirmed,
  onContact,
}: {
  api: string;
  slug: string;
  email: string;
  onEmail: (email: string) => void;
  confirmed: boolean;
  onConfirmed: () => void;
  onContact: (reason: ContactReason) => void;
}) {
  const [sent, setSent] = useState(false);
  const [code, setCode] = useState("");
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | undefined>();

  const run = async (action: () => Promise<void>) => {
    setBusy(true);
    setError(undefined);
    try {
      await action();
    } catch (e) {
      if (!(e instanceof ApiError) || e.status === 0 || e.status >= 500) onContact(failure(e));
      else setError(e.message);
      if (e instanceof ApiError && e.code === "CODE_EXPIRED") setSent(false);
    } finally {
      setBusy(false);
    }
  };

  const send = () =>
    run(async () => {
      await requestOwnerCode(api, slug, email.trim());
      setSent(true);
      setCode("");
    });
  const confirm = () =>
    run(async () => {
      await verifyOwnerCode(api, slug, email.trim(), code.trim());
      onEmail(email.trim().toLowerCase()); // as the Worker keeps it
      onConfirmed();
    });

  if (confirmed) return <p className="small">✓ Пошту власника підтверджено: {email}</p>;
  return (
    <>
      <Field label="Пошта власника *" hint="Та сама, з якої надсилали переклад: на неї прийде код." error={sent ? undefined : error}>
        <input type="email" placeholder="you@example.com" value={email} maxLength={254} readOnly={sent} onChange={(e) => onEmail(e.target.value)} />
      </Field>
      {sent && (
        <Field label="Код з листа *" hint="6 цифр. Лист може потрапити в спам." error={error}>
          <input className="mono" inputMode="numeric" autoComplete="one-time-code" maxLength={6} placeholder="000000" value={code} onChange={(e) => setCode(e.target.value.replace(/\D/g, ""))} />
        </Field>
      )}
      <div className="box__actions">
        {sent ? (
          <>
            <button type="button" className="button button--ghost" disabled={busy} onClick={send}>
              Надіслати ще раз
            </button>
            <button type="button" className="button" disabled={busy || code.trim().length !== 6} onClick={confirm}>
              Підтвердити
            </button>
          </>
        ) : (
          <button type="button" className="button" disabled={busy || !email.includes("@")} onClick={send}>
            {busy ? "Надсилаємо…" : "Надіслати код"}
          </button>
        )}
      </div>
    </>
  );
}

function Field({ label, hint, error, children }: { label: string; hint?: string; error?: string; children: ReactNode }) {
  return (
    <label className={error ? "field field--error" : "field"}>
      {label}
      {children}
      {error ? <span className="field__error">{error}</span> : hint && <span className="small muted">{hint}</span>}
    </label>
  );
}

function errorOf(errors: FieldError[], field: string): string | undefined {
  return errors.find((e) => e.field === field)?.message;
}

function closedReason(reason: string | null): ContactReason {
  if (reason === "full") return { title: "Місця немає", text: "У сховищі закінчується місце, тож прийом заявок на паузі. Напишіть мені — додам переклад вручну.", code: "UPLOAD_FULL" };
  if (reason === "busy") return { title: "Забагато заявок", text: "Зараз на перевірці багато заявок. Спробуйте за кілька годин або напишіть мені.", code: "UPLOAD_BUSY" };
  return { title: "Прийом вимкнено", text: "Прийом перекладів тимчасово вимкнено. Напишіть мені — додам вручну.", code: "UPLOAD_DISABLED" };
}

export function failure(e: unknown): ContactReason {
  if (e instanceof ApiError) return { title: "Не вдалося надіслати", text: e.message, code: e.code };
  return { title: "Не вдалося надіслати", text: "Щось пішло не так. Напишіть мені — розберемось або я додам переклад вручну.", code: "UNKNOWN" };
}
