#!/usr/bin/env python3
"""Rebuilds a translation package into the rePatch folder the console will get: for trying a
submission on a console before publishing it, or a package from make-vita-variant.py --package.

    apply-vita-package.py package.zip GAME [--patch UPDATE] [--tid PCSB00000] [--out work/try]

GAME is the decrypted game (ux0:app/<TID> copied with VitaShell «Open decrypted»), UPDATE its
decrypted update (ux0:patch/<TID>) when the package has deltas from it. Every original is checked
against the sha256 the package expects before anything is decoded, and every result after.

Writes OUT/rePatch/<TID>/...: copy that folder to ux0:rePatch/ on the console (keep a copy of
what is there first). Needs xdelta3. Nothing from the package is run.
"""
import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
import zipfile

PATH = re.compile(r"^[A-Za-z0-9_][A-Za-z0-9_ .+\-]*(/[A-Za-z0-9_][A-Za-z0-9_ .+\-]*)*$")


def fail(message):
    sys.exit(f"apply-vita-package: {message}")


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def check(path, want, what):
    if os.path.getsize(path) != want["size"] or sha256(path) != want["sha256"]:
        fail(f"{what}: not the file the package was made from (size or sha256 differ). Another game version?")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("package")
    p.add_argument("game", help="the decrypted game folder")
    p.add_argument("--patch", help="the decrypted update folder")
    p.add_argument("--tid", help="which edition, when the package has several")
    p.add_argument("--out", default="work/try")
    a = p.parse_args()

    with zipfile.ZipFile(a.package) as z:
        manifest = json.loads(z.read("manifest.json"))
        variants = manifest.get("variants", [])
        if a.tid:
            variants = [v for v in variants if v["tid"] == a.tid]
        if len(variants) != 1:
            fail("the package has these editions, choose one with --tid: " + ", ".join(f'{v["tid"]} v{v["app_ver"]}' for v in manifest.get("variants", [])))
        v = variants[0]
        folder = f'{v["tid"]}-{v["app_ver"].replace(".", "")}'
        out = os.path.join(a.out, "rePatch", v["tid"])
        print(f'{v["tid"]} v{v["app_ver"]} {v["region"]}: {len(v["files"])} files -> {out}')
        with tempfile.TemporaryDirectory() as tmp:
            for f in v["files"]:
                path = f["path"]
                if not PATH.match(path) or ".." in path.split("/"):
                    fail(f"bad path in the manifest: {path!r}")
                target = os.path.join(out, *path.split("/"))
                os.makedirs(os.path.dirname(target), exist_ok=True)
                if f["kind"] == "new":
                    with open(target, "wb") as w:
                        w.write(z.read(f"{folder}/{path}"))
                else:
                    root = a.patch if f["source"] == "patch" else a.game
                    if not root:
                        fail(f"{path} is a delta from the update: give --patch")
                    original = os.path.join(root, *path.split("/"))
                    if not os.path.isfile(original):
                        fail(f"{original}: not found")
                    check(original, f["src"], original)
                    delta = os.path.join(tmp, "d.vcdiff")
                    with open(delta, "wb") as w:
                        w.write(z.read(f"{folder}/{path}.vcdiff"))
                    subprocess.run(["xdelta3", "-d", "-f", "-s", original, delta, target], check=True)
                check(target, f["dst"], target)
                print(f'  {"Δ" if f["kind"] == "delta" else "+"} {path}  {os.path.getsize(target):,} bytes')
    print(f"Done. Copy {out} to ux0:rePatch/{v['tid']} on the console.")


if __name__ == "__main__":
    main()
