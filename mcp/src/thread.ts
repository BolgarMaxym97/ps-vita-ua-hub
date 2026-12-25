// What the worker thread runs (index.ts starts it with this file's bundle, build.mjs).

import { parentPort, workerData } from "node:worker_threads";
import type { BuildResult } from "../../worker/web/src/builder/protocol";
import type { Planned } from "./package";
import { run } from "./run";

export type Message = { progress: { label: string; done: number; total: number } } | { result: BuildResult } | { error: string };

const post = (message: Message) => parentPort!.postMessage(message);
let last = 0;
run(workerData as Planned[], (progress) => {
  if (Date.now() - last < 500) return;
  last = Date.now();
  post({ progress });
}).then(
  (result) => post({ result }),
  (e: unknown) => post({ error: e instanceof Error ? e.message : String(e) }),
);
