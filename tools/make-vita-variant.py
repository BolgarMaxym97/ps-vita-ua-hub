#!/usr/bin/env python3
"""One variant of a translation for the catalog: any game, any number of files.

    make-vita-variant.py --slug my-game --version 1.0.0 --tid PCSB00000 --app-ver 01.01 --region EU \
        --delta data/text.bin patch  orig/patch/data/text.bin  out/data/text.bin \
        --delta data/movie.mp4 app   orig/app/data/movie.mp4   out/data/movie.mp4 \
        --new   data/extra.dat       out/data/extra.dat \
        --out work/hub

    make-vita-variant.py --tid PCSB00000 --app-ver 01.01 --region EU --delta ... --package my-game.zip

--package ZIP: instead of --out, adds the variant to a translation package for the PS Vita UA Hub
    website (Додати переклад → «Готовий пакет»): manifest.json plus the deltas and new files. Run it
    once per game build with the same ZIP: a variant with the same TID and APP_VER is replaced.
    --slug and --version are not needed then: the website asks for them.
--delta PATH SOURCE ORIGINAL MODIFIED: the console rebuilds MODIFIED from its own ORIGINAL
    (SOURCE: app = the game, patch = its update) and a VCDIFF made here.
--new PATH FILE: a file the game does not have, downloaded as it is.
PATH is where the file goes under ux0:rePatch/<TID>/, the same as inside the game.

Writes to --out:
    r2/<key>          what goes to the R2 bucket, laid out by key
    variant.json      the variant as the catalog will show it (docs/CATALOG.md)
    variant.sql       replaces this variant's rows in D1 (the translation row is filled by hand)
    upload.sh         the wrangler commands that put both online; you run it, nothing here does
Needs xdelta3. Each delta is decoded back and compared before anything is written.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

BUCKET = "psvita-ua-hub-files"
DATABASE = "psvita-ua-hub"
SEGMENT = r"[A-Za-z0-9_][A-Za-z0-9_.+ -]*"  # worker/src/files.ts PATH


def fail(message):
    sys.exit(f"make-vita-variant: {message}")


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def check_path(path):
    if not re.fullmatch(rf"{SEGMENT}(?:/{SEGMENT})*", path) or ".." in path:
        fail(f"bad path {path!r}: a relative path inside the game, plain characters only")


def encode(original, modified, delta):
    # DJW secondary compression (the Hub's xdelta3 has no LZMA), no app header: same bytes every run.
    # The source window covers the whole original: with the default 64 MiB, data moved far away is stored again.
    window = 64 << 20
    while window < os.path.getsize(original):
        window *= 2
    subprocess.run(["xdelta3", "-e", "-9", "-S", "djw", "-A", "-B", str(window), "-f", "-s", original, modified, delta],
                   check=True)
    with tempfile.NamedTemporaryFile(dir=os.path.dirname(delta), delete=False) as tmp:
        check = tmp.name
    try:
        subprocess.run(["xdelta3", "-d", "-f", "-s", original, delta, check], check=True)
        if sha256(check) != sha256(modified):
            fail(f"{delta}: decodes to something else than {modified}")
    finally:
        os.remove(check)


def q(value):
    if value is None:
        return "NULL"
    if isinstance(value, int):
        return str(value)
    return "'" + str(value).replace("'", "''") + "'"


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--slug", help="needed with --out")
    p.add_argument("--version", help="of the translation, 1.0.0; needed with --out")
    p.add_argument("--tid", required=True, help="title id, PCSB00000")
    p.add_argument("--app-ver", required=True, help="APP_VER of the build it fits, 01.01")
    p.add_argument("--region", required=True, choices=["EU", "US", "JP", "ASIA"])
    p.add_argument("--delta", nargs=4, action="append", default=[], metavar=("PATH", "SOURCE", "ORIGINAL", "MODIFIED"))
    p.add_argument("--new", nargs=2, action="append", default=[], metavar=("PATH", "FILE"))
    where = p.add_mutually_exclusive_group(required=True)
    where.add_argument("--out", help="a folder: r2/, variant.json, variant.sql, upload.sh for the maintainer")
    where.add_argument("--package", help="a zip for the website; created, or the variant added to it")
    a = p.parse_args()

    if a.package:
        a.slug, a.version = "package", "0.0.0"
    if not a.slug or not re.fullmatch(r"[a-z0-9][a-z0-9-]*", a.slug) or a.slug == "hub":
        fail("bad --slug")
    if not a.version or not re.fullmatch(r"\d+\.\d+\.\d+", a.version):
        fail("bad --version")
    if not re.fullmatch(r"[A-Z]{4}\d{5}", a.tid):
        fail("bad --tid")
    if not re.fullmatch(r"\d\d\.\d\d", a.app_ver):
        fail("bad --app-ver")
    if not a.delta and not a.new:
        fail("no files: give --delta and/or --new")
    paths = [d[0] for d in a.delta] + [n[0] for n in a.new]
    if len(set(paths)) != len(paths):
        fail("the same PATH twice")
    if not shutil.which("xdelta3") and a.delta:
        fail("xdelta3 not found")

    prefix = f"{a.slug}/{a.version}/{a.tid}-{a.app_ver.replace('.', '')}"
    staging = tempfile.mkdtemp() if a.package else None
    r2 = staging or os.path.join(a.out, "r2")
    files = []

    for path, source, original, modified in a.delta:
        check_path(path)
        if source not in ("app", "patch"):
            fail(f"{path}: SOURCE is app or patch, not {source!r}")
        key = f"{prefix}/{path}.vcdiff"
        target = os.path.join(r2, key)
        os.makedirs(os.path.dirname(target), exist_ok=True)
        print(f"delta {path} ...", flush=True)
        encode(original, modified, target)
        files.append({
            "path": path, "kind": "delta", "source": source,
            "src": {"size": os.path.getsize(original), "sha256": sha256(original)},
            "dst": {"size": os.path.getsize(modified), "sha256": sha256(modified)},
            "key": key, "size": os.path.getsize(target), "sha256": sha256(target),
        })

    for path, source_file in a.new:
        check_path(path)
        key = f"{prefix}/{path}"
        target = os.path.join(r2, key)
        os.makedirs(os.path.dirname(target), exist_ok=True)
        shutil.copyfile(source_file, target)
        digest = sha256(target)
        if os.path.getsize(target) == 0:
            fail(f"{path}: empty file")
        files.append({
            "path": path, "kind": "new",
            "dst": {"size": os.path.getsize(target), "sha256": digest},
            "key": key, "size": os.path.getsize(target), "sha256": digest,
        })

    files.sort(key=lambda f: f["path"])
    if a.package:
        add_to_package(a.package, a, files, r2, prefix)
        shutil.rmtree(staging)
        return
    variant = {
        "tid": a.tid, "app_ver": a.app_ver, "region": a.region,
        "space": sum(f["dst"]["size"] + f["size"] for f in files),
        "files": files,
    }
    with open(os.path.join(a.out, "variant.json"), "w") as f:
        json.dump({"slug": a.slug, "version": a.version, "variant": variant}, f, indent=2, ensure_ascii=False)
        f.write("\n")

    where = f"slug = {q(a.slug)} AND title_id = {q(a.tid)} AND app_ver = {q(a.app_ver)}"
    vid = f"(SELECT id FROM variants WHERE {where})"
    sql = [
        f"-- {a.slug} {a.version}: {a.tid} {a.app_ver} {a.region}. Made by tools/make-vita-variant.py.",
        f"DELETE FROM variant_files WHERE variant_id = {vid};",
        f"DELETE FROM variants WHERE {where};",
        f"INSERT INTO variants (slug, title_id, app_ver, region) VALUES ({q(a.slug)}, {q(a.tid)}, {q(a.app_ver)}, {q(a.region)});",
    ]
    for f_ in files:
        src = f_.get("src", {})
        sql.append(
            "INSERT INTO variant_files (variant_id, path, kind, source, src_size, src_sha256, dst_size, dst_sha256, key, size, sha256) "
            f"VALUES ({vid}, {q(f_['path'])}, {q(f_['kind'])}, {q(f_.get('source'))}, {q(src.get('size'))}, {q(src.get('sha256'))}, "
            f"{q(f_['dst']['size'])}, {q(f_['dst']['sha256'])}, {q(f_['key'])}, {q(f_['size'])}, {q(f_['sha256'])});"
        )
    with open(os.path.join(a.out, "variant.sql"), "w") as f:
        f.write("\n".join(sql) + "\n")

    with open(os.path.join(a.out, "upload.sh"), "w") as f:
        f.write("#!/bin/sh\n# Puts the variant online. Run from worker/ (needs `npx wrangler login`). REMOTE: touches production.\n")
        f.write("set -eu\nOUT=$(cd \"$(dirname \"$0\")\" && pwd)\n")
        for f_ in files:
            f.write(f"npx wrangler r2 object put {q(BUCKET + '/' + f_['key'])} --file \"$OUT/r2/{f_['key']}\" --remote\n")
        f.write(f"npx wrangler d1 execute {DATABASE} --remote --file \"$OUT/variant.sql\"\n")
    os.chmod(os.path.join(a.out, "upload.sh"), 0o755)

    for f_ in files:
        print(f"{f_['kind']:5} {f_['path']}  {f_['dst']['size']} B  <- {f_['size']} B  {f_['key']}")
    print(f"space needed: {variant['space']} B\nwritten: {a.out}/variant.json, variant.sql, upload.sh, r2/")


def add_to_package(package, a, files, r2, prefix):
    """The variant into the website's package: manifest.json + <TID>-<APPVER digits>/<path>[.vcdiff]."""
    folder = f"{a.tid}-{a.app_ver.replace('.', '')}"
    manifest = {"format": 1, "variants": []}
    kept = {}
    if os.path.exists(package):
        with zipfile.ZipFile(package) as z:
            manifest = json.loads(z.read("manifest.json"))
            for name in z.namelist():
                if name != "manifest.json" and not name.startswith(folder + "/"):
                    kept[name] = z.read(name)
    manifest["variants"] = [v for v in manifest["variants"] if (v["tid"], v["app_ver"]) != (a.tid, a.app_ver)]
    entries = []
    for f_ in files:
        entry = {k: v for k, v in f_.items() if k != "key"}
        entries.append(entry)
    manifest["variants"].append({"tid": a.tid, "app_ver": a.app_ver, "region": a.region, "files": entries})
    manifest["variants"].sort(key=lambda v: (v["tid"], v["app_ver"]))
    tmp = package + ".tmp"
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("manifest.json", json.dumps(manifest, indent=2, ensure_ascii=False) + "\n")
        for name, data in kept.items():
            z.writestr(name, data)
        for f_ in files:
            name = folder + f_["key"][len(prefix):]
            z.write(os.path.join(r2, f_["key"]), name)
    os.replace(tmp, package)
    size = os.path.getsize(package)
    print(f"{package}: {len(manifest['variants'])} variant(s), {size} B" + ("  (over 50 MB: the website will not take it)" if size > 50 << 20 else ""))


if __name__ == "__main__":
    main()
