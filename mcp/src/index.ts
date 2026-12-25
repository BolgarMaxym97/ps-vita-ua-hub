import { Worker } from "node:worker_threads";
import { serveStdio } from "@modelcontextprotocol/server/stdio";
import { Hub } from "./hub";
import type { Builder } from "./package";
import { createServer } from "./server";
import { Store } from "./store";
import type { Message } from "./thread";

declare const __VERSION__: string;
declare const __THREAD__: string; // thread.ts, bundled

// A big game takes minutes of pure computing: in a thread of its own, so that the server
// goes on answering. Its script is inside this one: run from an address, there is no file to name.
const inThread: Builder = (editions, onProgress, signal) =>
  new Promise((resolve, reject) => {
    // stdout is the protocol's: nothing the thread prints may get there
    const thread = new Worker(__THREAD__, { eval: true, workerData: editions, stdout: true });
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

// stdout carries the protocol: anything meant for a person goes to stderr.
try {
  const hub = new Hub(process.env.HUB_URL || "https://psvita-ua-hub.bolgar-maxym.workers.dev", __VERSION__);
  const handle = serveStdio(() => createServer(hub, new Store(), inThread, __VERSION__));
  process.on("SIGINT", () => void handle.close());
} catch (e) {
  console.error(e instanceof Error ? e.message : e);
  process.exit(1);
}
