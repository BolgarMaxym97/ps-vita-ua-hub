// The checks the Worker and the GitHub Action run, here on what the person picked or the page made:
// they see what is wrong before anything is sent.

import { MAX_PATCH_BYTES } from "../../src/submission-form";
import { checkImage, checkWebImage, IMAGES } from "../../src/validate/content";
import { checkPackage, type Issue, type Manifest } from "../../src/validate/package";
import { readDirectory, ZipError } from "../../src/validate/zip";
import { sha256 } from "./submissions";

export interface PackageCheck {
  issues: Issue[];
  manifest: Manifest | null;
  sha256: string;
}

// A package made by tools/make-vita-variant.py --package: the full check, as the Action runs it.
export async function checkPackageFile(file: Blob): Promise<PackageCheck> {
  if (file.size > MAX_PATCH_BYTES) {
    return { issues: [{ level: "error", code: "PATCH_TOO_LARGE", message: `Пакет ${mb(file.size)}, а можна до ${mb(MAX_PATCH_BYTES)}.` }], manifest: null, sha256: "" };
  }
  const buffer = await file.arrayBuffer();
  const archive = new Uint8Array(buffer);
  const hash = await sha256(buffer);
  try {
    const report = await checkPackage(archive, readDirectory(archive), async (bytes) => sha256(bytes.slice().buffer));
    return { issues: report.issues, manifest: report.manifest, sha256: hash };
  } catch (e) {
    if (!(e instanceof ZipError)) throw e;
    return { issues: [{ level: "error", code: e.code, message: e.message }], manifest: null, sha256: hash };
  }
}

export async function checkPicture(kind: keyof typeof IMAGES, file: Blob, label?: string): Promise<{ issues: Issue[]; sha256: string }> {
  const buffer = await file.arrayBuffer();
  return { issues: checkImage(kind, new Uint8Array(buffer), label), sha256: await sha256(buffer) };
}

export async function checkWebPicture(file: Blob): Promise<{ issues: Issue[]; sha256: string }> {
  const buffer = await file.arrayBuffer();
  return { issues: checkWebImage(new Uint8Array(buffer)), sha256: await sha256(buffer) };
}

export function mb(bytes: number): string {
  return `${(bytes / 1024 / 1024).toFixed(1).replace(".", ",")} МБ`;
}
