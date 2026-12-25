// Builds the package from the planned editions: minutes of pure computing for a big game.

import { join } from "node:path";
import { MAX_PATCH_BYTES } from "../../worker/src/submission-form";
import { build, type InputFile } from "../../worker/web/src/builder/core";
import type { BuildResult } from "../../worker/web/src/builder/protocol";
import { fileAt, type Planned, type Progress } from "./package";

export function run(editions: Planned[], onProgress: Progress): Promise<BuildResult> {
  const folder = (root: string | null) => ({ get: (path: string) => (root === null ? undefined : fileAt(root, path)) });
  return build(
    {
      maxBytes: MAX_PATCH_BYTES,
      editions: editions.map((e) => ({
        tid: e.tid,
        app_ver: e.app_ver,
        region: e.region,
        repatch: e.files.map((path): [string, InputFile] => {
          const file = fileAt(e.repatch, path);
          if (!file) throw new Error(`${join(e.repatch, path)}: файл не вдалося прочитати.`);
          return [path, file];
        }),
        app: folder(e.app),
        patch: folder(e.patch),
      })),
    },
    onProgress,
  );
}
