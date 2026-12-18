// The folders an author picks on the upload page: their rePatch folder and the decrypted game (and
// its update). A folder comes either from <input webkitdirectory> (a flat FileList whose
// webkitRelativePath starts with the folder's name) or from drag and drop (a tree of entries).
// What each one is comes from its sce_sys/param.sfo, read the same way as the app reads it.

import { readSfo, type SfoInfo } from "../../../src/validate/sfo";

export interface PickedFolder {
  name: string; // the folder's own name, as the person sees it
  files: Map<string, File>; // path inside the folder ("sce_sys/param.sfo") -> file
}

// What the system leaves in folders on its own: never part of a game or a translation.
export const JUNK = /(^|\/)(\.DS_Store|Thumbs\.db|desktop\.ini|\._[^/]*|\.Spotlight-V100|\.Trashes|__MACOSX)(\/|$)/i;

export function fromFileList(list: FileList | File[]): PickedFolder | null {
  const files = [...list];
  if (files.length === 0) return null;
  const name = files[0].webkitRelativePath.split("/")[0] || "тека";
  const map = new Map<string, File>();
  for (const file of files) {
    const path = file.webkitRelativePath.split("/").slice(1).join("/");
    if (path && !JUNK.test(path)) map.set(path, file);
  }
  return { name, files: map };
}

// Drag and drop: each dropped item that is a folder, read whole.
export async function fromDrop(items: DataTransferItemList): Promise<PickedFolder[]> {
  const roots = [...items].map((i) => i.webkitGetAsEntry?.()).filter((e): e is FileSystemDirectoryEntry => !!e && e.isDirectory);
  return Promise.all(
    roots.map(async (root) => {
      const map = new Map<string, File>();
      await walk(root, "", map);
      return { name: root.name, files: map };
    }),
  );
}

async function walk(dir: FileSystemDirectoryEntry, prefix: string, out: Map<string, File>): Promise<void> {
  const reader = dir.createReader();
  // readEntries hands out at most 100 at a time: read until it gives none.
  for (;;) {
    const batch = await new Promise<FileSystemEntry[]>((resolve, reject) => reader.readEntries(resolve, reject));
    if (batch.length === 0) return;
    for (const entry of batch) {
      const path = prefix + entry.name;
      if (JUNK.test(path)) continue;
      if (entry.isDirectory) await walk(entry as FileSystemDirectoryEntry, `${path}/`, out);
      else out.set(path, await new Promise<File>((resolve, reject) => (entry as FileSystemFileEntry).file(resolve, reject)));
    }
  }
}

const TID = /^[A-Z]{4}\d{5}$/;

export type Classified =
  | { kind: "game"; folder: PickedFolder; sfo: SfoInfo; update: boolean } // app (gd) or its update (gp)
  | { kind: "repatch"; folder: PickedFolder; tid: string }
  | { kind: "encrypted"; folder: PickedFolder; tid: string | null }
  | { kind: "unknown"; folder: PickedFolder; reason: string };

// A folder with sce_sys/param.sfo is a game or its update. One that is named like a Title ID, or
// holds exactly one such folder (the whole rePatch), is the translation. The game's own folder
// copied off the memory card without decrypting has a param.sfo that does not read.
export async function classify(folder: PickedFolder): Promise<Classified> {
  const sfoFile = folder.files.get("sce_sys/param.sfo");
  if (sfoFile) {
    const sfo = readSfo(new Uint8Array(await sfoFile.arrayBuffer()));
    if (!sfo || !TID.test(sfo.tid)) return { kind: "encrypted", folder, tid: TID.test(folder.name) ? folder.name : null };
    return { kind: "game", folder, sfo, update: sfo.category === "gp" };
  }
  if (TID.test(folder.name)) return { kind: "repatch", folder, tid: folder.name };
  // the rePatch folder itself, or a folder above it: one Title ID folder inside
  const tops = new Set([...folder.files.keys()].map((p) => p.split("/")));
  for (const depth of [0, 1]) {
    const names = new Set([...tops].filter((parts) => parts.length > depth + 1).map((parts) => parts[depth]));
    const tids = [...names].filter((n) => TID.test(n));
    if (tids.length === 1 && names.size === 1) {
      const prefix = [...tops].find((parts) => parts[depth] === tids[0])!.slice(0, depth + 1).join("/") + "/";
      const files = new Map([...folder.files].filter(([p]) => p.startsWith(prefix)).map(([p, f]) => [p.slice(prefix.length), f]));
      return { kind: "repatch", folder: { name: tids[0], files }, tid: tids[0] };
    }
    if (tids.length > 1) return { kind: "unknown", folder, reason: `у теці кілька ігор (${tids.join(", ")}): виберіть теку однієї гри, напр. rePatch/${tids[0]}` };
  }
  return { kind: "unknown", folder, reason: "це не тека гри (немає sce_sys/param.sfo) і не тека перекладу (rePatch/<Title ID>)" };
}

export function folderSize(folder: PickedFolder): number {
  let n = 0;
  for (const f of folder.files.values()) n += f.size;
  return n;
}
