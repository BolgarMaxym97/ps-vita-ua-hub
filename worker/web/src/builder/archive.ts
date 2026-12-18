import { locateDirectory, parseDirectory, TAIL_SIZE } from "../../../src/validate/zip";
import { LIMITS, PATH } from "../../../src/validate/package";
import { JUNK } from "./folders";

export type Packed = { data: Blob; method: number; size: number; crc32: number };
export type Translation = { tid: string; files: Map<string, File | Packed> };

export function translation(name: string, input: Map<string, File | Packed>): Translation {
  const roots = new Set<string>();
  for (const path of input.keys()) {
    const match = /^((?:.*?\/)?[A-Z]{4}\d{5})\//.exec(path); // the system names them in capitals
    if (match) roots.add(match[1]);
  }
  if (roots.size > 1) throw new Error("Кілька видань. Додайте кожне окремо.");
  const root = [...roots][0];
  const id = name.replace(/\.zip$/i, "").toUpperCase();
  const tid = root?.split("/").pop()?.toUpperCase() ?? (/^[A-Z]{4}\d{5}$/.test(id) ? id : "");
  const files = new Map<string, File | Packed>();
  const seen = new Set<string>();
  for (const [raw, file] of input) {
    if (root && !raw.startsWith(root + "/")) {
      if (/\.(txt|md|url)$/i.test(raw)) continue;
      throw new Error("Зайві файли поза текою гри. Виберіть лише переклад.");
    }
    const path = root ? raw.slice(root.length + 1) : raw;
    if (!PATH.test(path) || path.includes("..") || seen.has(path.toLowerCase())) throw new Error("Некоректний або повторний шлях: " + path);
    seen.add(path.toLowerCase());
    files.set(path, file);
  }
  if (!files.size || files.has("sce_sys/param.sfo")) throw new Error("Виберіть файли перекладу, без самої гри.");
  return { tid, files };
}

export async function readTranslation(file: File): Promise<Translation> {
  const dir = locateDirectory(new Uint8Array(await file.slice(-TAIL_SIZE).arrayBuffer()), file.size);
  if (dir.size > 4 * 1024 * 1024) throw new Error("Зміст ZIP завеликий. Виберіть теку.");
  const entries = parseDirectory(new Uint8Array(await file.slice(dir.offset, dir.offset + dir.size).arrayBuffer()), dir.count);
  const files = new Map<string, Packed>();
  let end = 0;
  for (const e of entries.sort((a,b) => a.localOffset - b.localOffset)) {
    const path = e.name.replaceAll("\\", "/");
    if (path.endsWith("/") || JUNK.test(path)) continue;
    if (path === "manifest.json") throw new Error("Це готовий пакет. Виберіть «Готовий пакет».");
    if (path.split("/").some(p => !p || p === "." || p === "..") || files.has(path) || path.includes(":") ||
        (e.madeByOs === 3 && (e.externalAttrs >>> 28) === 10)) throw new Error("Небезпечний або повторний шлях: " + path);
    if (e.flags & 1 || ![0,8].includes(e.method)) throw new Error("Потрібен ZIP без пароля зі звичайним стисненням.");
    if (e.size > Math.max(1,e.compressedSize) * LIMITS.ratio) throw new Error("Надмірне стиснення. Розпакуйте ZIP самостійно й виберіть теку.");
    if (e.localOffset + 30 > dir.offset) throw new Error("Пошкоджений ZIP.");
    const h = new DataView(await file.slice(e.localOffset, e.localOffset + 30).arrayBuffer());
    const start = e.localOffset + 30 + h.getUint16(26,true) + h.getUint16(28,true);
    if (h.getUint32(0,true) !== 0x04034b50 || e.localOffset < end || start + e.compressedSize > dir.offset ||
        h.getUint16(8,true) !== e.method || (h.getUint16(6,true) & 1)) throw new Error("Пошкоджений ZIP.");
    end = start + e.compressedSize;
    files.set(path, { data: file.slice(start,end), method: e.method, size: e.size, crc32: e.crc32 });
  }
  return translation(file.name, files);
}

const table = Uint32Array.from({ length: 256 }, (_, n) => {
  for (let i = 0; i < 8; i++) n = (n >>> 1) ^ ((n & 1) ? 0xedb88320 : 0);
  return n;
});

// Stream one entry into a seekable Blob for xdelta. Check length before buffering each chunk.
export async function expand(entry: Packed): Promise<Blob> {
  const input = entry.data.stream();
  const bytes = entry.method === 8 ? input.pipeThrough(new DecompressionStream("deflate-raw")) : input;
  let crc = -1, size = 0;
  const checked = bytes.pipeThrough(new TransformStream<Uint8Array, Uint8Array>({
    transform(chunk, controller) {
      size += chunk.length;
      if (size > entry.size) throw new Error("Неправильний розмір файлу ZIP.");
      for (let i = 0; i < chunk.length; i++) crc = table[(crc ^ chunk[i]) & 255] ^ (crc >>> 8);
      controller.enqueue(chunk);
    },
  }));
  const blob = await new Response(checked).blob();
  if (size !== entry.size || (~crc >>> 0) !== entry.crc32) throw new Error("Пошкоджений файл у ZIP.");
  return blob;
}
