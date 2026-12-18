#!/usr/bin/env python3
"""Pictures of a translation for the catalog: icon, banner, screenshots. Any game.

    make-pictures.py --slug my-game --icon icon0.png --art pic0.png --art-y 105 \\
        --shot 1.png "Головне меню" --shot 2.png "Перший рівень" --out work/hub/pictures

--icon FILE        the game's sce_sys/icon0.png (transparency goes on white, as on the console)
--art FILE         any wide picture, usually sce_sys/pic0.png; scaled to 960 wide, a 150 px strip is cut
--art-y N          top of the strip (default: the middle). Look at banner.jpg and move it: the icon
                   covers x 26-122 of its lower half and the title starts at x 138
--shot FILE TEXT   up to six, in order; TEXT is the caption ("" for none). 960x544, as PS+START saves them
--web FILE         the box art for the website (any proportions): web.jpg, at most 800 px on its long side.
                   Alone (without --icon and --art) it changes only the box art of a published translation

Writes to --out: icon.png, banner.jpg, shots/N.jpg, preview.png (how the game page's header will look),
pictures.sql and upload.sh (you run it, nothing here does). Needs Pillow. docs/FILLING.md has the rest.
"""
import argparse
import hashlib
import os
import re
import sys

from PIL import Image

BUCKET = "psvita-ua-hub-files"
DATABASE = "psvita-ua-hub"
WIDTH, BANNER_H, SHOT = 960, 150, (960, 544)


def fail(message):
    sys.exit(f"make-pictures: {message}")


def sha256(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def q(value):
    return "NULL" if value is None else "'" + value.replace("'", "''") + "'"


def make_icon(source, path):
    icon = Image.open(source).convert("RGBA")
    if icon.size != (128, 128):
        icon = icon.resize((128, 128), Image.LANCZOS)
    ground = Image.new("RGBA", icon.size, "white")
    ground.alpha_composite(icon)
    ground.convert("RGB").save(path, optimize=True)


def make_banner(source, top, path):
    art = Image.open(source).convert("RGB")
    if art.width != WIDTH:
        art = art.resize((WIDTH, round(art.height * WIDTH / art.width)), Image.LANCZOS)
    if art.height < BANNER_H:
        fail(f"{source}: too low for a {WIDTH}x{BANNER_H} banner")
    if top is None:
        top = (art.height - BANNER_H) // 2
    if not 0 <= top <= art.height - BANNER_H:
        fail(f"--art-y must be 0..{art.height - BANNER_H}")
    art = art.crop((0, top, WIDTH, top + BANNER_H))
    # darker towards the bottom, for the white title
    shade = Image.new("L", (1, BANNER_H))
    for y in range(BANNER_H):
        shade.putpixel((0, y), int(max(0, (y - 60) / 90) * 150))
    Image.composite(Image.new("RGB", art.size, (22, 24, 29)), art, shade.resize(art.size)).save(path, quality=90)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--slug", required=True)
    p.add_argument("--icon")
    p.add_argument("--art")
    p.add_argument("--art-y", type=int)
    p.add_argument("--shot", nargs=2, action="append", default=[], metavar=("FILE", "TEXT"))
    p.add_argument("--web")
    p.add_argument("--out", required=True)
    a = p.parse_args()
    if bool(a.icon) != bool(a.art) or not (a.icon or a.web):
        fail("give --icon and --art, or --web, or all three")
    if a.shot and not a.icon:
        fail("--shot needs --icon and --art: the screenshots are replaced together with them")
    if not re.fullmatch(r"[a-z0-9][a-z0-9-]*", a.slug) or a.slug == "hub":
        fail("bad --slug")
    if len(a.shot) > 6:
        fail("six screenshots at most")

    os.makedirs(a.out, exist_ok=True)
    names, rows, sql = [], [], [f"-- Pictures of {a.slug}. Made by tools/make-pictures.py."]
    if a.web:
        web = os.path.join(a.out, "web.jpg")
        make_web(a.web, web)
        names.append("web.jpg")
        sql.append(f"UPDATE translations SET web_image_sha256 = {q(sha256(web))}, web_image_type = 'jpg', "
                   f"updated_at = strftime('%Y-%m-%dT%H:%M:%SZ', 'now') WHERE slug = {q(a.slug)};")
    if a.icon:
        make_set(a, names, rows, sql)
    with open(os.path.join(a.out, "pictures.sql"), "w") as f:
        f.write("\n".join(sql) + "\n")

    with open(os.path.join(a.out, "upload.sh"), "w") as f:
        f.write("#!/bin/sh\n# Puts the pictures online. Run from worker/ (needs `npx wrangler login`). REMOTE: touches production.\n"
                "# The translation's row must exist already.\nset -eu\nOUT=$(cd \"$(dirname \"$0\")\" && pwd)\n")
        for name in names:
            kind = "image/png" if name.endswith(".png") else "image/jpeg"
            f.write(f"npx wrangler r2 object put '{BUCKET}/{a.slug}/{name}' --file \"$OUT/{name}\" --content-type {kind} --remote\n")
        f.write(f"npx wrangler d1 execute {DATABASE} --remote --file \"$OUT/pictures.sql\"\n")
    os.chmod(os.path.join(a.out, "upload.sh"), 0o755)

    for name in names:
        print(f"{os.path.getsize(os.path.join(a.out, name)):>8} B  {a.slug}/{name}")
    print(f"look at the pictures in {a.out}, then run {a.out}/upload.sh from worker/")


def make_web(source, path):
    art = Image.open(source).convert("RGB")
    long, short = max(art.size), min(art.size)
    scale = max(min(1, 800 / long), 300 / short)
    if long * scale > 1600:
        fail(f"{source}: too elongated for box art")
    art = art.resize((round(art.width * scale), round(art.height * scale)), Image.LANCZOS)
    for quality in (88, 80, 70, 60):
        art.save(path, quality=quality, optimize=True, progressive=True)
        if os.path.getsize(path) <= 1024 * 1024:
            return
    fail(f"{source}: box art over 1 MB even at quality 60")


def make_set(a, names, rows, sql):
    os.makedirs(os.path.join(a.out, "shots"), exist_ok=True)
    icon, banner = os.path.join(a.out, "icon.png"), os.path.join(a.out, "banner.jpg")
    make_icon(a.icon, icon)
    make_banner(a.art, a.art_y, banner)
    names += ["icon.png", "banner.jpg"]
    for n, (source, caption) in enumerate(a.shot, 1):
        shot = Image.open(source).convert("RGB")
        if shot.size != SHOT:
            fail(f"{source}: {shot.width}x{shot.height}, a Vita screenshot is {SHOT[0]}x{SHOT[1]}")
        name = f"shots/{n}.jpg"
        shot.save(os.path.join(a.out, name), quality=90)
        names.append(name)
        rows.append(f"({q(a.slug)}, {n}, {q(sha256(os.path.join(a.out, name)))}, {q(caption or None)})")

    preview = Image.new("RGB", (WIDTH, 190), (22, 24, 29))
    preview.paste(Image.open(banner), (0, 0))
    preview.paste(Image.open(icon).resize((88, 88), Image.LANCZOS), (30, 88))
    preview.save(os.path.join(a.out, "preview.png"))

    sql.append(f"DELETE FROM screenshots WHERE slug = {q(a.slug)};")
    if rows:
        sql.append("INSERT INTO screenshots (slug, position, sha256, caption) VALUES\n " + ",\n ".join(rows) + ";")
    sql.append(f"UPDATE translations SET icon_sha256 = {q(sha256(icon))}, banner_sha256 = {q(sha256(banner))}, "
               f"updated_at = strftime('%Y-%m-%dT%H:%M:%SZ', 'now') WHERE slug = {q(a.slug)};")


if __name__ == "__main__":
    main()
