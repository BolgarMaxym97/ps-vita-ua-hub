// Builds the translation package (core.ts) in the background. Files are read piece by piece with
// FileReaderSync, so a game of several GB never sits in memory.

import { expand } from "./archive";
import { build, type InputFile } from "./core";
import type { ByteSource } from "./xdelta";
import type { BuildRequest, Edition, FromWorker } from "./protocol";

// Workers only, so not in the "dom" lib this project compiles against.
declare class FileReaderSync {
  readAsArrayBuffer(blob: Blob): ArrayBuffer;
}
const reader = new FileReaderSync();

function source(file: Blob): ByteSource {
  return { size: file.size, read: (offset, length) => new Uint8Array(reader.readAsArrayBuffer(file.slice(offset, offset + length))) };
}

function input(file: Edition["repatch"][number][1]): InputFile {
  return "data" in file ? { size: file.size, packed: true, open: async () => source(await expand(file)) } : { size: file.size, open: () => source(file) };
}

const folder = (files: Map<string, File>) => ({
  get(path: string) {
    const file = files.get(path);
    return file && input(file);
  },
});

function post(message: FromWorker) {
  (self as unknown as Worker).postMessage(message);
}

self.onmessage = async (event: MessageEvent<BuildRequest>) => {
  try {
    const { editions, maxBytes } = event.data;
    const result = await build(
      {
        maxBytes,
        editions: editions.map((e) => ({
          ...e,
          repatch: e.repatch.map(([path, file]): [string, InputFile] => [path, input(file)]),
          app: folder(e.app),
          patch: folder(e.patch),
        })),
      },
      (p) => post({ type: "progress", ...p }),
    );
    post({ type: "done", result });
  } catch (e) {
    post({ type: "failed", message: e instanceof Error ? e.message : String(e) });
  }
};
