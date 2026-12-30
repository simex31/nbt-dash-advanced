# SPDX-License-Identifier: GPL-3.0-only
"""Draw the two pages the way they are meant to look on the NBT screen (1024 x 374, split screen 690 x 374), from
the files the reader leaves (values, faults), the profile and sample CDS values. Runs on any PC with Pillow.

usage: python preview/render.py <profiles dir> <reader out dir> <cds.json> <images dir> <name>

The reader out dir holds values, faults and car (which value files the reader chose); <name> starts the image names.

On the head unit the page cannot draw text: like the F10 dashboard and the myNBT apps, every number is put together
from pre-rendered images. This preview uses the same fonts and the same 1024 x 374 frame, so what you see here is
what the image sets have to produce.
"""
import json
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

HERE = Path(__file__).resolve().parent
FONT_BOLD = HERE / "fonts" / "SairaCondensed-Bold.ttf"
FONT_MED = HERE / "fonts" / "SairaCondensed-Medium.ttf"
W, H, SPLIT_W = 1024, 374, 690

BG = (8, 12, 18)
PANEL = (20, 27, 36)
LINE = (38, 48, 62)
TEXT = (232, 238, 245)
DIM = (128, 142, 160)
OK = (88, 200, 140)
AMBER = (245, 176, 65)
RED = (238, 82, 82)
BLUE = (96, 170, 255)

# what each tile shows: key, label, unit, decimals, amber at, red at. The thresholds are indicative only; BMW publishes
# none for these values.
TILES = {
    "coolant":     ("COOLANT", "°C", 0, 108, 115),
    "engine_oil":  ("ENGINE OIL", "°C", 0, 130, 140),
    "gear_oil":    ("GEARBOX OIL", "°C", 0, 110, 125),
    "boost":       ("BOOST", "bar", 2, None, None),
    "soot":        ("DPF SOOT", "g", 1, 35, 45),
    "egt":         ("EXHAUST", "°C", 0, None, None),
    "battery":     ("BATTERY", "%", 0, None, None),
    "outside":     ("OUTSIDE", "°C", 0, None, None),
    "range":       ("RANGE", "km", 0, None, None),
    "cabin":       ("CABIN", "°C", 0, None, None),
    "rail":        ("RAIL", "bar", 0, None, None),
    "intake":      ("INTAKE AIR", "°C", 0, 50, 70),
    "torque":      ("TORQUE", "Nm", 0, None, None),
    "oil_press":   ("OIL PRESSURE", "bar", 1, None, None),
    "lambda":      ("LAMBDA", "", 2, None, None),
    "dpf_dp":      ("DPF PRESSURE", "hPa", 1, None, None),
    "dpf_km":      ("SINCE REGEN", "km", 0, None, None),
}


def font(size, bold=True):
    return ImageFont.truetype(str(FONT_BOLD if bold else FONT_MED), size)


GUESS = set()   # keys whose identifier is only a guess for this unit: drawn with a question mark


def load_profile(path):
    keys, units = [], []
    for line in Path(path).read_text().splitlines():
        parts = line.split()
        if not parts or parts[0].startswith("#"):
            continue
        if parts[0] == "value":
            keys.append(parts[1])
            if len(parts) > 13 and parts[13] == "guess":
                GUESS.add(parts[1])
        elif parts[0] == "faults":
            units.append((int(parts[1], 16), parts[3]))
    return keys, units


def load_values(path, keys):
    parts = Path(path).read_text().split()
    assert parts[0] == "V1" and len(parts) == 2 + 2 * len(keys), "values file does not match the profile"
    out = {}
    for i, key in enumerate(keys):
        age, tenths = int(parts[2 + 2 * i]), int(parts[3 + 2 * i])
        if age >= 0:
            out[key] = tenths / 10
    return out


def load_faults(path):
    units, current = [], None
    for line in Path(path).read_text().splitlines():
        p = line.split()
        if not p:
            continue
        if p[0] == "U":
            current = {"unit": int(p[1], 16), "state": p[2], "nrc": int(p[3], 16), "truncated": p[4] == "1", "codes": []}
            units.append(current)
        elif p[0] == "D":
            current["codes"].append((p[1], int(p[2], 16)))
    return units


def load_texts(path):
    texts = {}
    for line in Path(path).read_text().splitlines():
        if line.strip() and not line.startswith("#"):
            code, _, text = line.partition(" ")
            texts[code.upper()] = text.strip()
    return texts


def shown_values(values, cds):
    v = dict(values)
    v["coolant"] = cds["engine.temperature"]["engine"]
    v["engine_oil"] = v.get("oil_dde") or cds["engine.temperature"]["oil"]   # the engine's own sensor first
    v["battery"] = cds["sensors.battery"]
    v["outside"] = cds["sensors.temperatureExterior"]
    v["range"] = cds["sensors.fuel"]["range"]
    v["cabin"] = cds["sensors.temperatureInterior"]
    # boost: the absolute charge pressure above ambient, in bar; the OBD PIDs where the DME refuses the DIDs, as the
    # page does (apps/nbt-dash/page/model.hpp)
    boost_abs = v.get("boost_abs", v.get("boost_abs_obd"))
    ambient = v.get("ambient", v.get("ambient_obd"))
    if boost_abs is not None and ambient is not None:
        v["boost"] = (boost_abs - ambient) / 1000
    if "gear_oil" not in v and "gear_oil_dde" in v:   # the engine unit's copy when the gearbox cannot be read
        v["gear_oil"] = v["gear_oil_dde"]
    return v


def dpf_values(v):
    """the DPF panel's values: BMW identifiers first, the standard OBD-II PIDs when those are missing"""
    out = {}
    if "soot" in v:
        out["soot"] = (v["soot"], "soot" in GUESS)
    for name, keys in (("pressure", ("dpf_dp", "dpf_dp_obd")), ("km", ("dpf_km",)), ("temp", ("egt", "dpf_in_obd"))):
        for k in keys:
            if k in v:
                out[name] = (v[k], k in GUESS)
                break
    if "regen_mode" in v:   # the operating mode word in tenths, bit 1 (page/model.hpp)
        out["regen"] = (int(round(v["regen_mode"] * 10)) >> 1 & 1, False)
    elif "regen_obd" in v:
        out["regen"] = (int(v["regen_obd"]) & 1, False)
    return out


def colour(key, value):
    _, _, _, amber, red = TILES[key]
    if red is not None and value >= red:
        return RED
    if amber is not None and value >= amber:
        return AMBER
    return TEXT


def tile(d, box, key, value):
    x0, y0, x1, y1 = box
    d.rounded_rectangle(box, 10, fill=PANEL)
    label, unit, decimals, _, _ = TILES[key]
    d.text((x0 + 14, y0 + 8), label + (" ?" if key in GUESS else ""), font=font(17, False), fill=DIM)
    text = "–" if value is None else f"{value:.{decimals}f}"
    c = DIM if value is None else colour(key, value)
    f = font(46)
    d.text((x0 + 14, y1 - 10), text, font=f, fill=c, anchor="ls")
    w = d.textlength(text, font=f)
    d.text((x0 + 20 + w, y1 - 14), unit, font=font(20, False), fill=DIM, anchor="ls")


def dpf_panel(d, box, dpf, compact=False):
    x0, y0, x1, y1 = box
    d.rounded_rectangle(box, 10, fill=PANEL)
    d.text((x0 + 14, y0 + 8), "DPF", font=font(17, False), fill=DIM)
    if "regen" in dpf:
        running = dpf["regen"][0]
        label = "REGENERATING" if running else "NO REGENERATION"
        f = font(15)
        w = int(d.textlength(label, font=f)) + 16
        c = AMBER if running else DIM
        d.rounded_rectangle((x1 - 14 - w, y0 + 8, x1 - 14, y0 + 30), 11, outline=c, width=2)
        d.text((x1 - 14 - w // 2, y0 + 25), label, font=f, fill=c, anchor="ms")
    # soot load, large, with a bar to 50 g (35 g amber, 45 g red: the F10 dashboard's indicative N47 limits)
    y = y0 + 44
    if "soot" in dpf:
        soot, guess = dpf["soot"]
        c = RED if soot >= 45 else AMBER if soot >= 35 else TEXT
        d.text((x0 + 14, y + 52), f"{soot:.1f}", font=font(58), fill=c, anchor="ls")
        w = d.textlength(f"{soot:.1f}", font=font(58))
        d.text((x0 + 20 + w, y + 46), "g soot" + (" ?" if guess else ""), font=font(20, False), fill=DIM, anchor="ls")
        bx0, bx1, by = x0 + 14, x1 - 14, y + 64
        d.rounded_rectangle((bx0, by, bx1, by + 10), 5, fill=LINE)
        fill = bx0 + int((bx1 - bx0) * max(0.0, min(soot, 50.0)) / 50.0)
        if fill > bx0 + 4:
            d.rounded_rectangle((bx0, by, fill, by + 10), 5, fill=c if c != TEXT else OK)
        y = by + 22
    else:
        d.text((x0 + 14, y + 30), "no soot reading for this engine", font=font(18, False), fill=DIM, anchor="ls")
        y += 44
    rows = [("pressure", "Pressure", "hPa", 1), ("km", "Since regeneration", "km", 0), ("temp", "Exhaust in", "°C", 0)]
    for key, label, unit, dec in rows[: 2 if compact else 3]:
        if key not in dpf:
            continue
        value, guess = dpf[key]
        d.line((x0 + 14, y, x1 - 14, y), fill=LINE)
        d.text((x0 + 14, y + 30), label + (" ?" if guess else ""), font=font(19, False), fill=DIM, anchor="ls")
        d.text((x1 - 14, y + 30), f"{value:.{dec}f} {unit}", font=font(26), fill=TEXT, anchor="rs")
        y += 40


def fault_summary(units, names):
    parts = []
    for u in units:
        name = names.get(u["unit"], f"{u['unit']:02X}").replace("_", " ").capitalize()
        if u["state"] != "read":
            parts.append((f"{name}: no answer" if u["state"] == "silent" else f"{name}: not read", DIM))
            continue
        n = len(u["codes"])
        active = any(s & 0x01 for _, s in u["codes"])
        parts.append((f"{name}: {n} fault{'s' if n != 1 else ''}" if n else f"{name}: no faults",
                      RED if active else AMBER if n else OK))
    return parts


def dashboard(values, cds, faults, names, split=False):
    width = SPLIT_W if split else W
    img = Image.new("RGB", (width, H), BG)
    d = ImageDraw.Draw(img)
    v = shown_values(values, cds)
    dpf = dpf_values(v)
    order = ["coolant", "engine_oil", "gear_oil", "boost", "intake", "oil_press", "torque", "rail", "battery",
             "outside", "range", "cabin"]          # a value this car does not have makes room for the next
    if dpf:   # a diesel with DPF readings: the DPF panel on the left, six tiles (four in split screen) beside it
        panel_w = 300 if split else 340
        dpf_panel(d, (16, 16, 16 + panel_w, 300), dpf, compact=split)
        gx, cols, count = 16 + panel_w + 10, 2 if split else 3, 4 if split else 6
    else:
        gx, cols, count = 16, 3 if split else 4, 6 if split else 8
    keys = [k for k in order if k in v][:count]
    gap, gy, ch = 10, 16, 137
    cw = (width - gx - 16 - (cols - 1) * gap) // cols
    for i, key in enumerate(keys):
        cx, cy = gx + (i % cols) * (cw + gap), gy + (i // cols) * (ch + gap)
        tile(d, (cx, cy, cx + cw, cy + ch), key, v.get(key))
    # the bottom line: doors and lights from CDS, and what the last fault scan found
    y = 322
    doors_open = [k for k, s in cds["sensors.doors"].items() if s]
    status = [("Doors open" if doors_open else "Doors closed", AMBER if doors_open else OK),
              ("Lights on" if cds["controls.headlights"] else "Lights off", TEXT)]
    x = 20
    for text, c in status + fault_summary(faults, names):
        d.ellipse((x, y + 9, x + 10, y + 19), fill=c)
        d.text((x + 16, y + 22), text, font=font(20, False), fill=TEXT, anchor="ls")
        x += 30 + int(d.textlength(text, font=font(20, False)))
        if x > width - 120:
            break
    if GUESS & set(values):
        d.text((width - 20, y + 22), "? not checked on this engine", font=font(16, False), fill=DIM, anchor="rs")
    return img


STATUS_CHIPS = [(0x01, "ACTIVE", RED), (0x08, "STORED", AMBER), (0x04, "PENDING", DIM)]


def chip(d, x, y, status):
    for bit, label, c in STATUS_CHIPS:
        if status & bit:
            w = int(d.textlength(label, font=font(15))) + 16
            d.rounded_rectangle((x, y, x + w, y + 22), 11, outline=c, width=2)
            d.text((x + w // 2, y + 17), label, font=font(15), fill=c, anchor="ms")
            return w
    return 0


def fault_page(faults, names, texts, car, split=False):
    width = SPLIT_W if split else W
    img = Image.new("RGB", (width, H), BG)
    d = ImageDraw.Draw(img)
    d.text((20, 40), "FAULT CODES", font=font(30), fill=TEXT, anchor="ls")
    found = " · ".join(sgbd for sgbd in car.values() if sgbd != "-")
    d.text((width - 20, 40), (found + " · " if found and not split else "") + "read only, nothing is cleared",
           font=font(17, False), fill=DIM, anchor="rs")
    cols = len(faults) or 1
    cw = (width - 40 - (cols - 1) * 12) // cols
    for i, u in enumerate(faults):
        x0, y0 = 20 + i * (cw + 12), 56
        d.rounded_rectangle((x0, y0, x0 + cw, H - 16), 10, fill=PANEL)
        name = names.get(u["unit"], "unit").replace("_", " ").upper()
        d.text((x0 + 14, y0 + 32), name, font=font(22), fill=TEXT, anchor="ls")
        if u["state"] == "refused":
            d.text((x0 + 14, y0 + 70), f"The unit refused the read (NRC {u['nrc']:02X})", font=font(19, False), fill=AMBER, anchor="ls")
            continue
        if u["state"] != "read":
            text = "No answer: no unit, or not reachable" if u["state"] == "silent" else "Not read yet"
            f = font(19 if cols < 3 else 16, False)
            d.text((x0 + 14, y0 + 70), text, font=f, fill=DIM, anchor="ls")
            continue
        n = len(u["codes"])
        d.text((x0 + cw - 14, y0 + 32), f"{n} fault{'s' if n != 1 else ''}", font=font(19, False),
               fill=OK if not n else TEXT, anchor="rs")
        if not n:
            d.text((x0 + 14, y0 + 74), "No faults stored", font=font(22, False), fill=OK, anchor="ls")
        y = y0 + 52
        for code, status in u["codes"][:5]:
            d.line((x0 + 14, y, x0 + cw - 14, y), fill=LINE)
            d.text((x0 + 14, y + 32), code, font=font(28), fill=TEXT, anchor="ls")
            chip(d, x0 + 14 + int(d.textlength(code, font=font(28))) + 14, y + 13, status)
            text = texts.get(code, "")
            if text:
                f = font(16, False)
                while d.textlength(text, font=f) > cw - 28 and len(text) > 4:
                    text = text[:-2].rstrip() + "…"
                d.text((x0 + 14, y + 52), text, font=f, fill=DIM, anchor="ls")
            y += 58
        more = n - 5 + (1 if u["truncated"] else 0)
        if more > 0:
            d.text((x0 + 14, H - 28), f"+ {more} more, turn the controller to scroll", font=font(16, False), fill=DIM, anchor="ls")
    return img


def load_car(path):
    """unit -> (SGBD, profile file) from the reader's car file"""
    car = {}
    for line in Path(path).read_text().splitlines():
        p = line.split()
        if len(p) == 6 and p[0] == "I1":
            car[int(p[1], 16)] = (p[4], p[5])
    return car


def main(argv):
    if len(argv) != 6:
        print(__doc__)
        return 2
    profiles, out_dir, cds_path, images, stem = argv[1:]
    car = load_car(Path(out_dir) / "car")
    keys, units = [], []
    for unit in (0x12, 0x18):
        k, u = load_profile(Path(profiles) / car[unit][1])
        keys += k
        units += u
    names = {u: n for u, n in units}
    values = load_values(Path(out_dir) / "values", keys)
    faults = load_faults(Path(out_dir) / "faults")
    cds = json.loads(Path(cds_path).read_text())
    texts = load_texts(HERE / "fault-texts.cfg")
    sgbds = {unit: sgbd for unit, (sgbd, _) in car.items()}
    Path(images).mkdir(parents=True, exist_ok=True)
    for split in (False, True):
        tag = "-split" if split else ""
        dashboard(values, cds, faults, names, split).save(Path(images) / f"{stem}-dashboard{tag}.png")
        fault_page(faults, names, texts, sgbds, split).save(Path(images) / f"{stem}-faults{tag}.png")
    print(f"images for {stem} in {images}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
