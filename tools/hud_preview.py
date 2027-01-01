# SPDX-License-Identifier: GPL-3.0-only
"""Draws tools/hud_preview.cpp's text into one picture: each layout at four times its size, with the edges of what a HUD
shows. The shapes are the service's own; the texts beside them are only hinted at, as their real places are BMW's.
usage: hud_preview.py IN OUT.png"""
import sys
from PIL import Image, ImageDraw, ImageFont
from pathlib import Path

SCALE, COLUMNS = 4, 4
# the drawing area and what is seen of it (docs/FINDINGS.md)
AREAS = {"6WA-full": ((207, 152), (24, 0, 144, 113)), "6WA-extended": ((184, 94), (0, 0, 184, 94)), "6WB": ((176, 116), (0, 0, 176, 116))}
INK = {4: (240, 240, 240), 7: (255, 255, 255), 13: (110, 110, 110), 2: (255, 140, 0), 3: (150, 0, 0), 9: (20, 20, 20)}


def main(source, target):
    font = ImageFont.truetype(str(Path(__file__).resolve().parents[1] / "preview/fonts/SairaCondensed-Medium.ttf"), 30)
    pictures = []
    for line in Path(source).read_text().splitlines():
        word, _, rest = line.partition(" ")
        if word == "picture":
            pictures.append({"title": rest, "shapes": []})
        elif word == "shape":
            colour, *points = rest.split()
            pictures[-1]["shapes"].append((int(colour), [tuple(map(int, p.split(","))) for p in points]))
        else:
            pictures[-1][word] = rest
    w, h = 212 * SCALE, 158 * SCALE + 60
    sheet = Image.new("RGB", (min(COLUMNS, len(pictures)) * w, -(-len(pictures) // COLUMNS) * h), (40, 40, 40))
    for n, p in enumerate(pictures):
        ox, oy = n % COLUMNS * w, n // COLUMNS * h
        d = ImageDraw.Draw(sheet)
        d.text((ox + 10, oy + 6), f"{p['title']}   [{p.get('top', '')}]  [{p.get('rpm', '')}]" + ("  bar" if "bar" in p else ""), (150, 200, 255), font)
        oy += 50
        (aw, ah), seen = AREAS[p["title"].split()[0]]
        d.rectangle((ox, oy, ox + aw * SCALE, oy + ah * SCALE), (0, 0, 0))
        d.rectangle([c * SCALE + (ox, oy)[i % 2] for i, c in enumerate(seen)], outline=(0, 90, 0))
        for colour, points in p["shapes"]:
            d.polygon([(ox + x * SCALE, oy + y * SCALE) for x, y in points], INK.get(colour, (255, 0, 255)))
    sheet.save(target)


if __name__ == "__main__":
    main(*sys.argv[1:3])
