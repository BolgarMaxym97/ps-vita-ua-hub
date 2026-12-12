#!/usr/bin/env python3
"""A Hub release for self-update, from its VPK.

    make-hub-release.py --version 1.1.0 [--min-version 1.0.0] [--notes "Що нового"] UAHub.vpk --out work/hub-release

Writes to --out:
    r2/hub/<version>/<path>   every file of the VPK, as the console fetches them
    hub.sql                   the release as a draft (published = 0) with its file list
    upload.sh                 the wrangler commands that put it online; you run it, nothing here does
Publish with: UPDATE hub_releases SET published = 1 WHERE version = '<version>';
"""
import argparse
import hashlib
import os
import re
import sys
import zipfile

BUCKET = "psvita-ua-hub-files"
DATABASE = "psvita-ua-hub"
SEGMENT = r"[A-Za-z0-9_][A-Za-z0-9_.+ -]*"  # worker/src/files.ts PATH
VERSION = r"\d+\.\d+\.\d+"


def fail(message):
    sys.exit(f"make-hub-release: {message}")


def q(value):
    if value is None:
        return "NULL"
    if isinstance(value, int):
        return str(value)
    return "'" + str(value).replace("'", "''") + "'"


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--version", required=True)
    p.add_argument("--min-version", help="Hubs older than this must update before using the catalog")
    p.add_argument("--notes")
    p.add_argument("vpk")
    p.add_argument("--out", required=True)
    a = p.parse_args()

    if not re.fullmatch(VERSION, a.version):
        fail("bad --version")
    if a.min_version and not re.fullmatch(VERSION, a.min_version):
        fail("bad --min-version")

    files = []
    with zipfile.ZipFile(a.vpk) as z:
        for info in z.infolist():
            if info.is_dir():
                continue
            path = info.filename
            if not re.fullmatch(rf"{SEGMENT}(?:/{SEGMENT})*", path) or ".." in path:
                fail(f"unsupported file name in the VPK: {path!r}")
            data = z.read(info)
            target = os.path.join(a.out, "r2", "hub", a.version, path)
            os.makedirs(os.path.dirname(target), exist_ok=True)
            with open(target, "wb") as f:
                f.write(data)
            files.append((path, len(data), hashlib.sha256(data).hexdigest()))
    if not any(path == "eboot.bin" for path, _, _ in files):
        fail("no eboot.bin in the VPK")
    files.sort()

    sql = [
        f"-- Hub {a.version}. Made by tools/make-hub-release.py. A draft until published.",
        f"DELETE FROM hub_files WHERE version = {q(a.version)};",
        f"DELETE FROM hub_releases WHERE version = {q(a.version)};",
        f"INSERT INTO hub_releases (version, min_version, notes, published) VALUES ({q(a.version)}, {q(a.min_version)}, {q(a.notes)}, 0);",
    ]
    sql += [
        f"INSERT INTO hub_files (version, path, size, sha256) VALUES ({q(a.version)}, {q(path)}, {size}, {q(digest)});"
        for path, size, digest in files
    ]
    with open(os.path.join(a.out, "hub.sql"), "w") as f:
        f.write("\n".join(sql) + "\n")

    with open(os.path.join(a.out, "upload.sh"), "w") as f:
        f.write("#!/bin/sh\n# Puts the release online as a draft. Run from worker/ (needs `npx wrangler login`). REMOTE: touches production.\n")
        f.write("set -eu\nOUT=$(cd \"$(dirname \"$0\")\" && pwd)\n")
        for path, _, _ in files:
            key = f"hub/{a.version}/{path}"
            f.write(f"npx wrangler r2 object put {q(BUCKET + '/' + key)} --file \"$OUT/r2/{key}\" --remote\n")
        f.write(f"npx wrangler d1 execute {DATABASE} --remote --file \"$OUT/hub.sql\"\n")
    os.chmod(os.path.join(a.out, "upload.sh"), 0o755)

    print(f"Hub {a.version}: {len(files)} files, {sum(s for _, s, _ in files)} B -> {a.out}")


if __name__ == "__main__":
    main()
