// xdelta3 (web/xdelta/xdwasm.c) behind plain functions. A file is anything that can hand out a
// piece of itself synchronously: a File through FileReaderSync in the Web Worker, a node file in
// the tests. The wasm module is not re-entrant: one call at a time.

import createXdModule, { type XdModule } from "./xdwasm.mjs";

export interface ByteSource {
  size: number;
  read(offset: number, length: number): Uint8Array;
}

export type Progress = (done: number) => void;

export class XdeltaError extends Error {}

export interface Xdelta {
  encode(original: ByteSource, translated: ByteSource, progress?: Progress): Uint8Array;
  decode(original: ByteSource, delta: Uint8Array, progress?: Progress): { size: number; sha256: string };
  sha256(file: ByteSource, progress?: Progress): string;
}

export async function loadXdelta(): Promise<Xdelta> {
  // Set before each call: which files the module reads and where the delta goes.
  let files: [ByteSource | null, ByteSource | null] = [null, null];
  let chunks: Uint8Array[] = [];
  let onProgress: Progress = () => {};
  let module: XdModule;

  module = await createXdModule({
    xdRead(which, offset, buf, len) {
      const file = files[which];
      if (!file) return -1;
      const length = Math.min(len, file.size - offset);
      if (length <= 0) return 0;
      try {
        const bytes = file.read(offset, length);
        module.HEAPU8.set(bytes, buf);
        return bytes.byteLength;
      } catch {
        return -1;
      }
    },
    xdWrite(buf, len) {
      chunks.push(module.HEAPU8.slice(buf, buf + len));
      return 0;
    },
    xdProgress: (done) => onProgress(done),
  });

  const fail = (): never => {
    throw new XdeltaError(module.UTF8ToString(module._xd_error()) || "xdelta3");
  };

  return {
    encode(original, translated, progress) {
      files = [original, translated];
      chunks = [];
      onProgress = progress ?? (() => {});
      try {
        if (module._xd_encode(original.size, translated.size) !== 0) fail();
        return join(chunks);
      } finally {
        files = [null, null];
        chunks = [];
      }
    },

    decode(original, delta, progress) {
      files = [original, null];
      onProgress = progress ?? (() => {});
      const input = module._malloc(delta.byteLength);
      const out = module._malloc(40); // 32 bytes of sha256, then the size as a double
      try {
        module.HEAPU8.set(delta, input);
        if (module._xd_decode(original.size, input, delta.byteLength, out, out + 32) !== 0) fail();
        return { sha256: hex(module.HEAPU8.slice(out, out + 32)), size: module.HEAPF64[(out + 32) / 8] };
      } finally {
        module._free(input);
        module._free(out);
        files = [null, null];
      }
    },

    sha256(file, progress) {
      files = [file, null];
      onProgress = progress ?? (() => {});
      const out = module._malloc(32);
      try {
        if (module._xd_sha256(0, file.size, out) !== 0) throw new XdeltaError("не вдалося прочитати файл");
        return hex(module.HEAPU8.slice(out, out + 32));
      } finally {
        module._free(out);
        files = [null, null];
      }
    },
  };
}

function join(chunks: Uint8Array[]): Uint8Array {
  const out = new Uint8Array(chunks.reduce((n, c) => n + c.byteLength, 0));
  let at = 0;
  for (const c of chunks) {
    out.set(c, at);
    at += c.byteLength;
  }
  return out;
}

function hex(bytes: Uint8Array): string {
  return Array.from(bytes, (b) => b.toString(16).padStart(2, "0")).join("");
}
