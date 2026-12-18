// Starts build.worker.ts on the editions the author put together and waits for its package.

import type { BuildRequest, BuildResult, FromWorker } from "./protocol";

export interface BuildProgress {
  label: string;
  done: number;
  total: number;
}

export function buildPackage(request: BuildRequest, onProgress: (p: BuildProgress) => void): { result: Promise<BuildResult>; cancel: () => void } {
  const worker = new Worker(new URL("./build.worker.ts", import.meta.url), { type: "module" });
  const result = new Promise<BuildResult>((resolve, reject) => {
    worker.onmessage = (event: MessageEvent<FromWorker>) => {
      const message = event.data;
      if (message.type === "progress") onProgress(message);
      else {
        worker.terminate();
        if (message.type === "done") resolve(message.result);
        else reject(new Error(message.message));
      }
    };
    worker.onerror = (event) => {
      worker.terminate();
      // A game file too big for the browser's memory ends here.
      reject(new Error(event.message || "Браузеру забракло пам'яті. Спробуйте Chrome або Firefox на комп'ютері."));
    };
    worker.postMessage(request);
  });
  return { result, cancel: () => worker.terminate() };
}
