import { fileURLToPath } from "node:url";
import { isMainThread, parentPort, Worker, workerData } from "node:worker_threads";
import { serveStdio } from "@modelcontextprotocol/server/stdio";
import type { BuildResult } from "../../worker/web/src/builder/protocol";
import { Hub } from "./hub";
import { run, type Builder, type Planned } from "./package";
import { createServer } from "./server";
import { Store } from "./store";

declare const __VERSION__: string;

type Message = { progress: { label: string; done: number; total: number } } | { result: BuildResult } | { error: string };

// A big game takes minutes of pure computing: in a thread of its own (this same file), so that the
// server goes on answering.
const inThread: Builder = (editions, onProgress, signal) =>
  new Promise((resolve, reject) => {
    // stdout is the protocol's: nothing the thread prints may get there
    const thread = new Worker(fileURLToPath(import.meta.url), { workerData: editions, stdout: true });
    const stop = () => void thread.terminate();
    signal?.addEventListener("abort", stop, { once: true });
    if (signal?.aborted) stop();
    thread.on("message", (message: Message) => {
      if ("progress" in message) onProgress(message.progress);
      else if ("result" in message) resolve(message.result);
      else reject(new Error(message.error));
    });
    thread.on("error", reject);
    thread.on("exit", () => {
      signal?.removeEventListener("abort", stop);
      reject(new Error("Збирання пакета перервано.")); // does nothing after a result
    });
  });

if (isMainThread) {
  // stdout carries the protocol: anything meant for a person goes to stderr.
  try {
    const hub = new Hub(process.env.HUB_URL || "https://psvita-ua-hub.bolgar-maxym.workers.dev", __VERSION__);
    const handle = serveStdio(() => createServer(hub, new Store(), inThread, __VERSION__));
    process.on("SIGINT", () => void handle.close());
  } catch (e) {
    console.error(e instanceof Error ? e.message : e);
    process.exit(1);
  }
} else {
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
}
