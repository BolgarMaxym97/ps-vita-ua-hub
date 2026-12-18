// The pictures of a translation, made in the browser from whatever the author has - usually the
// game's own sce_sys/icon0.png and pic0.png - the same way tools/make-pictures.py makes them:
// icon 128x128 on white (PNG), banner a 960x150 strip of a wide picture darkened towards the
// bottom for the white title (JPEG), screenshots 960x544 (JPEG), the website's box art (JPEG).
// The checks (src/validate/content.ts) then see exactly what the app will show.

import { IMAGES, WEB_IMAGE } from "../../src/validate/content";

export interface Made {
  blob: Blob;
  url: string; // for the preview
}

async function load(file: Blob): Promise<ImageBitmap> {
  try {
    return await createImageBitmap(file);
  } catch {
    throw new Error("Це не картинка або браузер не може її відкрити (потрібен PNG чи JPEG).");
  }
}

function canvas(width: number, height: number): [HTMLCanvasElement, CanvasRenderingContext2D] {
  const c = document.createElement("canvas");
  c.width = width;
  c.height = height;
  const ctx = c.getContext("2d")!;
  ctx.imageSmoothingQuality = "high";
  return [c, ctx];
}

function toBlob(c: HTMLCanvasElement, type: string, quality?: number): Promise<Blob> {
  return new Promise((resolve, reject) => c.toBlob((b) => (b ? resolve(b) : reject(new Error("Не вдалося зберегти картинку."))), type, quality));
}

// A JPEG under `maxBytes`: the quality goes down until it fits.
async function jpeg(c: HTMLCanvasElement, maxBytes: number): Promise<Blob> {
  for (const quality of [0.9, 0.85, 0.8, 0.7, 0.6, 0.5]) {
    const blob = await toBlob(c, "image/jpeg", quality);
    if (blob.size <= maxBytes) return blob;
  }
  throw new Error("Картинка завелика навіть після стиснення.");
}

function made(blob: Blob): Made {
  return { blob, url: URL.createObjectURL(blob) };
}

export async function makeIcon(file: Blob): Promise<Made> {
  const image = await load(file);
  const [c, ctx] = canvas(IMAGES.icon.width, IMAGES.icon.height);
  ctx.fillStyle = "#fff"; // transparency goes on white, as on the console
  ctx.fillRect(0, 0, c.width, c.height);
  ctx.drawImage(image, 0, 0, c.width, c.height);
  const blob = await toBlob(c, "image/png");
  if (blob.size > IMAGES.icon.maxBytes) throw new Error("Іконка завелика.");
  return made(blob);
}

// How far down a wide picture can go for the banner: the strip's top, 0..max.
export async function bannerRange(file: Blob): Promise<number> {
  const image = await load(file);
  return Math.max(0, Math.round((image.height * IMAGES.banner.width) / image.width) - IMAGES.banner.height);
}

export async function makeBanner(file: Blob, top: number | null): Promise<Made> {
  const image = await load(file);
  const { width, height } = IMAGES.banner;
  const scaled = Math.round((image.height * width) / image.width);
  if (scaled < height) throw new Error(`Картинка надто низька для банера ${width}×${height}: потрібна ширша й вища, напр. sce_sys/pic0.png гри.`);
  const y = Math.min(Math.max(0, top ?? Math.floor((scaled - height) / 2)), scaled - height);
  const [c, ctx] = canvas(width, height);
  ctx.drawImage(image, 0, -y, width, scaled);
  // darker towards the bottom, for the white title
  const shade = ctx.createLinearGradient(0, 60, 0, height);
  shade.addColorStop(0, "rgba(22, 24, 29, 0)");
  shade.addColorStop(1, "rgba(22, 24, 29, 0.59)");
  ctx.fillStyle = shade;
  ctx.fillRect(0, 60, width, height - 60);
  return made(await jpeg(c, IMAGES.banner.maxBytes));
}

// A screenshot: PS+START saves 960x544 already; anything else is scaled to cover it.
export async function makeShot(file: Blob): Promise<Made> {
  const image = await load(file);
  const { width, height } = IMAGES.shot;
  const scale = Math.max(width / image.width, height / image.height);
  const [c, ctx] = canvas(width, height);
  const w = image.width * scale;
  const h = image.height * scale;
  ctx.drawImage(image, (width - w) / 2, (height - h) / 2, w, h);
  return made(await jpeg(c, IMAGES.shot.maxBytes));
}

// The website's box art: any proportions, at most 800 px on its long side.
export async function makeWebImage(file: Blob): Promise<Made> {
  const image = await load(file);
  if (Math.min(image.width, image.height) < WEB_IMAGE.minSide) {
    throw new Error(`Обкладинка ${image.width}×${image.height}: кожна сторона має бути від ${WEB_IMAGE.minSide} px.`);
  }
  const long = Math.max(image.width, image.height);
  const short = Math.min(image.width, image.height);
  if (long / short > WEB_IMAGE.maxSide / WEB_IMAGE.minSide) throw new Error("Обкладинка надто видовжена: потрібна звичайна обкладинка гри.");
  // at most 800 px long, but never under minSide short
  const scale = Math.max(Math.min(1, 800 / long), WEB_IMAGE.minSide / short);
  const width = Math.round(image.width * scale);
  const height = Math.round(image.height * scale);
  const [c, ctx] = canvas(width, height);
  ctx.fillStyle = "#fff";
  ctx.fillRect(0, 0, width, height);
  ctx.drawImage(image, 0, 0, width, height);
  return made(await jpeg(c, WEB_IMAGE.maxBytes));
}
