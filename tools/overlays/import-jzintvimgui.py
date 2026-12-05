#!/usr/bin/env python3
"""Import the keypad overlay cards from a jzIntvImGui checkout into
data/overlays/ (developer tool, run by hand; the build never runs it).

Usage:
  import-jzintvimgui.py --src <jzIntvImGui checkout> --names <name_list.c>
                        --out <repo>/data/overlays [--sheet <grid.png>]

Copies every overlay JPG byte for byte and writes manifest.tsv:

  card  <title>  <left.jpg>  <right.jpg|->  <crop x0,y0,x1,y1>  <right crop|->
  crc   <CRC32 hex>  <title>  <ini|name_list>
  name  <raw name>   <title>  <alias|game_name|name_list>
  alias rows are written as name rows with source "alias".

A card's title is its left file name without ".jpg". jzIntvImGui's ini
(MIT) maps CRC32 sections to cards; same-name CRCs from jzIntv's public
domain name_list.c are added so a .rom of the same game matches too.

--sheet draws the canonical key grid (DESIGN-intv.md: 11.4 mm keys at
7.60/21.50/35.40 x 26.25/41.23/56.21/71.18 mm on a 55.6 x 90.4 mm card)
over every crop and saves a contact sheet, to check by eye that the art's
keys sit on the grid. Needs Pillow; run with python3 -I.
"""

import argparse
import re
import shutil
import sys
from pathlib import Path

from PIL import Image, ImageDraw

EXCLUDE = {"Space Cunt (Mattel Prototype)", "Space Cunt (Intelligentvision)"}

# File names the user's FujiNet netplay ports (and plain short names) use.
ALIASES = {
    "Baseball": "Major League Baseball",
    "Basketball": "NBA Basketball",
    "Soccer": "NASL Soccer",
    "Golf": "PGA Golf",
    "Bowling": "PBA Bowling",
    "Hockey": "NHL Hockey",
    "Football": "NFL Football",
    "Skiing": "U.S. Ski Team Skiing",
    "Chess": "USCF Chess",
    "Backgammon": "ABPA Backgammon",
}

CARD_MM = (55.6, 90.4)
KEY_MM = 11.4
COLS_MM = (7.60, 21.50, 35.40)
ROWS_MM = (26.25, 41.23, 56.21, 71.18)
W, H = 300, 478


def parse_ini(path: Path):
    """[0xCRC] sections -> list of dicts (crc, game_name, left, right)."""
    out, cur = [], None
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        m = re.match(r"^\[0x([0-9A-Fa-f]+)\]\s*$", line)
        if m:
            cur = {"crc": int(m.group(1), 16)}
            out.append(cur)
            continue
        if line.startswith("["):
            cur = None
            continue
        if cur is None or " = " not in line:
            continue
        k, v = line.split(" = ", 1)
        cur[k.strip()] = v.strip()
    return out


def parse_name_list(path: Path):
    """name_list.c -> list of (crc, name)."""
    text = path.read_text(encoding="latin-1")
    out = []
    for m in re.finditer(r'\{\s*0x([0-9A-Fa-f]{8})\s*,\s*-?\d+\s*,\s*\d+\s*,'
                         r'\s*\d+\s*,\s*"((?:[^"\\]|\\.)*)"', text):
        out.append((int(m.group(1), 16), m.group(2)))
    return out


def norm(s: str) -> str:
    """The same normaliser as core/src/overlay.c (for collision reports)."""
    s = s.replace("\\", "/").rsplit("/", 1)[-1]
    s = re.sub(r"\.[A-Za-z0-9]{1,5}$", "", s)
    s = re.sub(r"\([^)]*\)|\[[^\]]*\]|\{[^}]*\}", " ", s)
    s = s.replace("&", " and ").lower()
    s = re.sub(r"[^a-z0-9]+", " ", s).strip()
    if s.startswith("the "):
        s = s[4:]
    if s.endswith(" the"):
        s = s[:-4]
    return s


DEFAULT_CROP = (2, 2, 297, 475)


def crop_box(img: Image.Image):
    """The card's outline: the non-black bounding box. A dark card's edge
    can be as dark as the scan's black surround, so when the box would cut
    more than 8 px from a side, or comes out at an aspect no real card has,
    use DEFAULT_CROP (the scans' typical 2-3 px margin)."""
    g = img.convert("L").point(lambda v: 255 if v > 40 else 0)
    bb = g.getbbox()
    if not bb:
        return DEFAULT_CROP
    x0, y0, x1, y1 = bb[0], bb[1], bb[2] - 1, bb[3] - 1
    if (x0 > 8 or y0 > 8 or x1 < img.width - 1 - 8 or y1 < img.height - 1 - 8):
        return DEFAULT_CROP
    aspect = (x1 - x0 + 1) / (y1 - y0 + 1)
    if not 0.605 <= aspect <= 0.635:
        return DEFAULT_CROP
    return (x0, y0, x1, y1)


def grid_image(img: Image.Image, box, label: str) -> Image.Image:
    c = img.crop((box[0], box[1], box[2] + 1, box[3] + 1)).convert("RGB")
    sx = c.width / CARD_MM[0]
    sy = c.height / CARD_MM[1]
    d = ImageDraw.Draw(c)
    for r in ROWS_MM:
        for col in COLS_MM:
            d.rectangle((col * sx, r * sy, (col + KEY_MM) * sx,
                         (r + KEY_MM) * sy), outline=(0, 255, 0), width=2)
    d.text((4, c.height - 12), label[:40], fill=(255, 255, 0))
    return c


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", required=True, type=Path)
    ap.add_argument("--names", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--sheet", type=Path)
    a = ap.parse_args()

    ini = parse_ini(a.src / "app/bin/jzIntvImGui.default.ini")
    jpg_dir = a.src / "app/bin/resources/Images/Overlays"
    names = parse_name_list(a.names)

    cards = {}      # title -> {"left", "right"}
    crcs = {}       # crc -> (title, source)
    rows_name = []  # (raw, title, source)
    problems = []

    for e in ini:
        left = e.get("overlay_file_name")
        if not left:
            continue
        title = left[:-4] if left.lower().endswith(".jpg") else left
        if title in EXCLUDE:
            continue
        right = e.get("overlay_right_file_name")
        c = cards.setdefault(title, {"left": left, "right": None})
        if right:
            if c["right"] and c["right"] != right:
                problems.append(f"{title}: two right cards {c['right']} / {right}")
            c["right"] = right
        if e["crc"] in crcs and crcs[e["crc"]][0] != title:
            problems.append(f"CRC {e['crc']:08X}: {crcs[e['crc']][0]} vs {title}")
            continue
        crcs[e["crc"]] = (title, "ini")
        gn = e.get("game_name")
        if gn:
            rows_name.append((gn, title, "game_name"))

    # Same-name siblings from name_list.c: a CRC whose name_list name is
    # the name of an ini-mapped CRC gets the same card.
    by_name = {}
    for crc, nm in names:
        by_name.setdefault(nm, []).append(crc)
    nl_name = {crc: nm for crc, nm in names}
    for crc, (title, src) in list(crcs.items()):
        nm = nl_name.get(crc)
        if nm is None:
            continue
        rows_name.append((nm, title, "name_list"))
        for sib in by_name[nm]:
            if sib not in crcs:
                crcs[sib] = (title, "name_list")

    for raw, title in ALIASES.items():
        if title not in cards:
            problems.append(f"alias {raw}: no card {title}")
            continue
        rows_name.append((raw, title, "alias"))

    # Check and copy the images.
    a.out.mkdir(parents=True, exist_ok=True)
    crops = {}
    sheet = []
    for title in sorted(cards):
        for side in ("left", "right"):
            fn = cards[title][side]
            if not fn:
                continue
            p = jpg_dir / fn
            if not p.is_file():
                problems.append(f"missing {fn}")
                continue
            img = Image.open(p)
            img.load()
            if img.size != (W, H) or img.format != "JPEG":
                problems.append(f"{fn}: {img.format} {img.size}")
            crops[fn] = crop_box(img)
            shutil.copyfile(p, a.out / fn)
            if a.sheet:
                sheet.append(grid_image(img, crops[fn], fn[:-4]))

    # Name collisions after normalisation (report only; overlay.c ranks).
    prio = {"alias": 0, "title": 1, "game_name": 2, "name_list": 3}
    seen = {}
    for raw, title, src in rows_name + [(t, t, "title") for t in cards]:
        k = norm(raw)
        if not k:
            continue
        old = seen.get(k)
        if old and old[0] != title and prio[old[1]] == prio[src]:
            problems.append(f"name '{k}': {old[0]} vs {title} ({src})")
        if not old or prio[src] < prio[old[1]]:
            seen[k] = (title, src)

    with (a.out / "manifest.tsv").open("w", encoding="utf-8", newline="\n") as f:
        f.write("# Keypad overlay cards: generated by "
                "tools/overlays/import-jzintvimgui.py, then hand-editable.\n"
                "# card <title> <left.jpg> <right.jpg|-> <crop> <right crop|->"
                "  (crop = x0,y0,x1,y1 inclusive)\n"
                "# crc  <CRC32> <title> <source>\n"
                "# name <raw name> <title> <alias|game_name|name_list>\n")
        for title in sorted(cards):
            c = cards[title]
            rc = crops.get(c["right"]) if c["right"] else None
            f.write("\t".join([
                "card", title, c["left"], c["right"] or "-",
                ",".join(map(str, crops[c["left"]])),
                ",".join(map(str, rc)) if rc else "-"]) + "\n")
        for crc in sorted(crcs):
            title, src = crcs[crc]
            f.write(f"crc\t{crc:08X}\t{title}\t{src}\n")
        done = set()
        for raw, title, src in sorted(rows_name, key=lambda r: (r[1], prio[r[2]], r[0])):
            if (raw, title) in done or raw == title:
                continue
            done.add((raw, title))
            f.write(f"name\t{raw}\t{title}\t{src}\n")

    if a.sheet and sheet:
        cols = 15
        cw, ch = sheet[0].width, sheet[0].height
        rows = (len(sheet) + cols - 1) // cols
        out = Image.new("RGB", (cols * (cw + 4), rows * (ch + 4)), (40, 40, 40))
        for i, im in enumerate(sheet):
            out.paste(im.resize((cw, ch)), ((i % cols) * (cw + 4), (i // cols) * (ch + 4)))
        out.save(a.sheet)

    print(f"{len(cards)} cards, {sum(1 for c in cards.values() if c['right'])} "
          f"with a right card, {len(crcs)} CRCs, {len(rows_name)} names")
    for p in problems:
        print("NOTE:", p)
    return 0


if __name__ == "__main__":
    sys.exit(main())
