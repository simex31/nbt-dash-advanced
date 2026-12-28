# SPDX-License-Identifier: GPL-3.0-only
# Draws what the head unit page shows, from the page code's own choice of pictures: tests/test_page_model (NBT Dash) or
# tests/test_hud_page_host (NBT HUD) writes the picture number of each model per scene, the app's panel/layout.py the description (positions) and the pictures. Full screen
# and split screen, on a dark background like iDrive's.
#
# usage: python tools/page_preview.py LAYOUT_DIR SCENES_DIR OUT_DIR
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

from PIL import Image

layout, scenes, out = (Path(a) for a in sys.argv[1:4])
out.mkdir(parents=True, exist_ok=True)
root = ET.parse(next(layout.glob("*.xml"))).getroot()
spots = {}
for widget in root.iter("image"):
    model = int(widget.get("model"))
    props = {p.get("id"): p for p in widget.find("properties")}

    def value(key, split):
        node = props[key]
        full = int(node.get("value"))
        cond = node.find("condition")
        if cond is None:
            return full
        return int(cond.find("assignments")[1].get("value")) if split else full

    spots[model] = {split: (value("20", split) - 4, value("21", split) - 8) for split in (False, True)}

for scene in sorted(scenes.glob("*.ids")):
    ids = dict(tuple(map(int, line.split())) for line in scene.read_text().splitlines())
    for split, width in ((False, 1024), (True, 690)):
        page = Image.new("RGBA", (width, 374), (18, 22, 28, 255))
        for model, image_id in ids.items():
            x, y = spots[model][split]
            if x >= width:
                continue
            picture = Image.open(layout / "pictures" / f"{image_id}.png").convert("RGBA")
            page.alpha_composite(picture, (x, y))
        name = scene.stem + ("-split" if split else "")
        page.convert("RGB").save(out / f"{name}.png")
        print(out / f"{name}.png")
