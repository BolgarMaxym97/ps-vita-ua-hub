// Messages between the upload page and build.worker.ts.

import type { Issue, Manifest, Region } from "../../../src/validate/package";

export interface Edition {
  tid: string;
  app_ver: string; // of the update when there is one, else of the game: what the console reports
  region: Region;
  repatch: [string, File | import("./archive").Packed][]; // path under rePatch/<TID>/ -> the translated file
  app: Map<string, File>; // the decrypted game
  patch: Map<string, File>; // its decrypted update; empty without one
}

export interface BuildRequest {
  editions: Edition[];
  maxBytes: number;
}

export interface BuildResult {
  issues: Issue[];
  manifest: Manifest;
  skipped: string[]; // files of the rePatch folder identical to the game's
  zip: Uint8Array | null; // null when there are errors
  sha256: string;
}

export type FromWorker =
  | { type: "progress"; label: string; done: number; total: number }
  | { type: "done"; result: BuildResult }
  | { type: "failed"; message: string };
