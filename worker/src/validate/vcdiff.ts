// A VCDIFF delta (RFC 3284, as xdelta3 writes it), read without decoding it: enough to tell
// whether the Hub can apply it and whether it builds a file of the promised size. The app's
// xdelta3 (app/CMakeLists.txt) knows no secondary compressor but DJW and no custom code table;
// a delta made with `xdelta3 -S lzma` or another tool's options would fail on the console.
//
// Layout: magic D6 C3 C4 00, Hdr_Indicator, [secondary id], [code table], [app header], then
// windows: Win_Indicator, [source segment size, position], delta length, target window length,
// Delta_Indicator, data/instructions/addresses lengths, [Adler-32], the three sections.

export interface VcdiffInfo {
  windows: number;
  targetSize: number; // what the windows build, in all
  sourceEnd: number; // the furthest byte of the original any window reads
  secondary: "none" | "djw";
  checksums: boolean; // every window has xdelta's Adler-32 of its output
}

const VCD_DECOMPRESS = 0x01;
const VCD_CODETABLE = 0x02;
const VCD_APPHEADER = 0x04;
const VCD_SOURCE = 0x01;
const VCD_TARGET = 0x02;
const VCD_ADLER32 = 0x04;
const DJW = 1;
const SECONDARY_NAMES: Record<number, string> = { 1: "DJW", 2: "LZMA", 16: "FGK" };

export const VCDIFF_MAGIC = [0xd6, 0xc3, 0xc4, 0x00];

export function isVcdiff(bytes: Uint8Array): boolean {
  return VCDIFF_MAGIC.every((b, i) => bytes[i] === b);
}

// Returns what the delta holds, or why the Hub could not apply it (Ukrainian, for the author).
export function readVcdiff(bytes: Uint8Array): VcdiffInfo | string {
  if (!isVcdiff(bytes)) return "це не дельта VCDIFF";
  let p = 4;
  const byte = (): number => {
    if (p >= bytes.byteLength) throw new Truncated();
    return bytes[p++];
  };
  // RFC 3284 integer: 7 bits per byte, high bit set on all but the last. 64 bits at most.
  const integer = (): number => {
    let value = 0;
    for (let i = 0; i < 10; i++) {
      const b = byte();
      value = value * 128 + (b & 0x7f);
      if ((b & 0x80) === 0) {
        if (!Number.isSafeInteger(value)) throw new Truncated();
        return value;
      }
    }
    throw new Truncated();
  };

  try {
    const header = byte();
    if (header & ~(VCD_DECOMPRESS | VCD_CODETABLE | VCD_APPHEADER)) return "невідомі прапорці в заголовку дельти";
    let secondary: VcdiffInfo["secondary"] = "none";
    if (header & VCD_DECOMPRESS) {
      const id = byte();
      if (id !== DJW) {
        const name = SECONDARY_NAMES[id] ?? `№${id}`;
        return `дельту стиснуто способом ${name}, а хаб уміє лише DJW. Зробіть її через сайт або з параметром -S djw`;
      }
      secondary = "djw";
    }
    if (header & VCD_CODETABLE) return "дельта з власною таблицею кодів, хаб таку не прочитає";
    if (header & VCD_APPHEADER) {
      const length = integer();
      p += length;
      if (p > bytes.byteLength) throw new Truncated();
    }

    let windows = 0;
    let targetSize = 0;
    let sourceEnd = 0;
    let checksums = true;
    while (p < bytes.byteLength) {
      const indicator = byte();
      if (indicator & ~(VCD_SOURCE | VCD_TARGET | VCD_ADLER32)) return `невідомі прапорці у вікні ${windows + 1}`;
      if ((indicator & VCD_SOURCE) && (indicator & VCD_TARGET)) return `вікно ${windows + 1} посилається і на оригінал, і на результат`;
      if (indicator & (VCD_SOURCE | VCD_TARGET)) {
        const size = integer();
        const position = integer();
        if (indicator & VCD_SOURCE) sourceEnd = Math.max(sourceEnd, position + size);
        else if (position + size > targetSize) return `вікно ${windows + 1} посилається на ще не зібрані дані`;
      }
      const length = integer();
      const end = p + length;
      if (end > bytes.byteLength) throw new Truncated();
      const target = integer();
      const deltaIndicator = byte();
      if (deltaIndicator & ~0x07) return `невідомі прапорці стиснення у вікні ${windows + 1}`;
      if (deltaIndicator !== 0 && secondary === "none") return `вікно ${windows + 1} стиснуте, а заголовок дельти цього не каже`;
      const sections = integer() + integer() + integer();
      if (indicator & VCD_ADLER32) p += 4;
      else checksums = false;
      if (p + sections !== end) return `розміри вікна ${windows + 1} не сходяться`;
      p = end;
      targetSize += target;
      windows++;
    }
    if (windows === 0) return "дельта порожня";
    return { windows, targetSize, sourceEnd, secondary, checksums };
  } catch (e) {
    if (e instanceof Truncated) return "дельта обрізана";
    throw e;
  }
}

class Truncated extends Error {}
