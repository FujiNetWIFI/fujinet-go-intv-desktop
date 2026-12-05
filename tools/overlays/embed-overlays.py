#!/usr/bin/env python3
"""Generate a C file embedding the keypad overlay cards (data/overlays/).

Usage: embed-overlays.py <out.c> --manifest <manifest.tsv> --dir <data/overlays>
       embed-overlays.py <out.c> --none

Each JPG becomes one string literal (printable ASCII as is, every other
byte a 3-digit octal escape): a 9 MB brace list of byte initialisers would
take GCC about a gigabyte of memory to compile, a string literal a few
seconds. The manifest becomes sorted tables (cards by title, CRCs by
value, names in file order) for core/src/overlay.c; names go out raw, the
C code normalises them. --none (WITH_INTV_OVERLAYS=OFF) writes empty tables.

Standard library only; the build runs it with python3 -I.
"""

import sys
from pathlib import Path

W, H = 300, 478
PRIO = {"alias": 0, "title": 1, "game_name": 2, "name_list": 3}


def die(msg: str) -> None:
    sys.exit(f"embed-overlays.py: {msg}")


def jpeg_size(data: bytes, name: str):
    """Width and height from the first SOF marker."""
    if data[:2] != b"\xff\xd8":
        die(f"{name}: not a JPEG")
    i = 2
    while i + 4 <= len(data):
        if data[i] != 0xFF:
            die(f"{name}: bad marker at {i}")
        m = data[i + 1]
        if m == 0xFF:
            i += 1
            continue
        if m in (0xD8, 0x01) or 0xD0 <= m <= 0xD7:
            i += 2
            continue
        seg = int.from_bytes(data[i + 2:i + 4], "big")
        if m in (0xC0, 0xC1, 0xC2, 0xC3, 0xC5, 0xC6, 0xC7,
                 0xC9, 0xCA, 0xCB, 0xCD, 0xCE, 0xCF):
            h = int.from_bytes(data[i + 5:i + 7], "big")
            w = int.from_bytes(data[i + 7:i + 9], "big")
            return w, h
        i += 2 + seg
    die(f"{name}: no SOF marker")


def c_string(data: bytes, out) -> None:
    line = []
    n = 0
    for b in data:
        if 0x20 <= b < 0x7F and b not in (0x22, 0x5C, 0x3F):
            line.append(chr(b))
            n += 1
        else:
            line.append(f"\\{b:03o}")
            n += 4
        if n >= 96:
            out.write('    "' + "".join(line) + '"\n')
            line, n = [], 0
    if line:
        out.write('    "' + "".join(line) + '"\n')


def c_quote(s: str) -> str:
    out = []
    for ch in s.encode("utf-8"):
        if 0x20 <= ch < 0x7F and ch not in (0x22, 0x5C, 0x3F):
            out.append(chr(ch))
        else:
            out.append(f"\\{ch:03o}")
    return '"' + "".join(out) + '"'


def parse_crop(s: str, name: str):
    if s == "-":
        return None
    v = [int(x) for x in s.split(",")]
    if len(v) != 4 or not (0 <= v[0] < v[2] < W and 0 <= v[1] < v[3] < H):
        die(f"{name}: bad crop {s}")
    return v


def main() -> int:
    a = sys.argv[1:]
    if len(a) < 2:
        die(__doc__)
    out_path = Path(a[0])
    cards, crcs, names, images = [], [], [], []
    if a[1] != "--none":
        if len(a) != 5 or a[1] != "--manifest" or a[3] != "--dir":
            die(__doc__)
        manifest, jdir = Path(a[2]), Path(a[4])
        rows = [ln.split("\t") for ln in
                manifest.read_text(encoding="utf-8").splitlines()
                if ln and not ln.startswith("#")]
        titles = {}
        for r in rows:
            if r[0] != "card":
                continue
            if len(r) != 6:
                die(f"card row needs 6 fields: {r}")
            title, left, right, lcrop, rcrop = r[1:]
            if title in titles:
                die(f"duplicate card {title}")
            titles[title] = (left, None if right == "-" else right,
                             parse_crop(lcrop, left),
                             parse_crop(rcrop, right) if right != "-" else None)
        order = sorted(titles, key=lambda t: (t.casefold(), t))
        index = {t: i for i, t in enumerate(order)}
        for t in order:
            left, right, lcrop, rcrop = titles[t]
            li = len(images)
            images.append((left, lcrop))
            ri = -1
            if right:
                ri = len(images)
                images.append((right, rcrop))
            cards.append((t, li, ri))
        seen = set()
        for r in rows:
            if r[0] == "crc":
                crc = int(r[1], 16)
                if crc in seen:
                    die(f"duplicate CRC {r[1]}")
                if r[2] not in index:
                    die(f"CRC {r[1]}: no card {r[2]}")
                seen.add(crc)
                crcs.append((crc, index[r[2]]))
            elif r[0] == "name":
                if r[2] not in index:
                    die(f"name {r[1]}: no card {r[2]}")
                if r[3] not in PRIO:
                    die(f"name {r[1]}: bad source {r[3]}")
                names.append((r[1], index[r[2]], PRIO[r[3]]))
            elif r[0] != "card":
                die(f"unknown row {r[0]}")
        crcs.sort()
        blobs = []
        for fn, crop in images:
            data = (jdir / fn).read_bytes()
            if jpeg_size(data, fn) != (W, H):
                die(f"{fn}: not {W}x{H}")
            blobs.append(data)
    else:
        blobs = []

    out_path.parent.mkdir(parents=True, exist_ok=True)
    with out_path.open("w", encoding="utf-8", newline="\n") as out:
        out.write("/* Generated by tools/overlays/embed-overlays.py -- do not "
                  "edit.\n * The keypad overlay cards from data/overlays/: "
                  "see its README.md and COMPLIANCE.md. */\n\n")
        out.write('#include "overlays_embedded.h"\n\n')
        for i, data in enumerate(blobs):
            out.write(f"static const char ov_jpg_{i}[] =\n")
            c_string(data, out)
            out.write(";\n\n")
        if images:
            out.write("const intv_overlay_image intv_overlay_images[] = {\n")
            for i, (fn, crop) in enumerate(images):
                c = ", ".join(str(v) for v in crop)
                out.write(f"    {{ ov_jpg_{i}, sizeof ov_jpg_{i} - 1, "
                          f"{{ {c} }} }},\n")
            out.write("};\n")
            out.write("const intv_overlay_card intv_overlay_cards[] = {\n")
            for t, li, ri in cards:
                out.write(f"    {{ {c_quote(t)}, {li}, {ri} }},\n")
            out.write("};\n")
            out.write("const intv_overlay_crc intv_overlay_crcs[] = {\n")
            for crc, ci in crcs:
                out.write(f"    {{ 0x{crc:08X}u, {ci} }},\n")
            out.write("};\n")
            out.write("const intv_overlay_name intv_overlay_names[] = {\n")
            for raw, ci, p in names:
                out.write(f"    {{ {c_quote(raw)}, {ci}, {p} }},\n")
            out.write("};\n")
        else:
            out.write("const intv_overlay_image intv_overlay_images[1];\n"
                      "const intv_overlay_card intv_overlay_cards[1];\n"
                      "const intv_overlay_crc intv_overlay_crcs[1];\n"
                      "const intv_overlay_name intv_overlay_names[1];\n")
        out.write(f"\nconst int intv_overlay_image_count = {len(images)};\n"
                  f"const int intv_overlay_card_count = {len(cards)};\n"
                  f"const int intv_overlay_crc_count = {len(crcs)};\n"
                  f"const int intv_overlay_name_count = {len(names)};\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
