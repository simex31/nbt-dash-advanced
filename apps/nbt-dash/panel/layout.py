# SPDX-License-Identifier: GPL-3.0-only
# NBT Dash's page: every model the page code switches, the pictures each can show, and where they sit in the full
# 1024 px layout and in iDrive's 690 px split screen. Writes the iDrive description (NbtDash.xml), yields the pictures
# for the image archive, and writes page/plan.hpp with the same numbers for the page code.
#
# iDrive limits (platform/wrapper-page/README.md, tools/build/idrive_page.py): at most 60 images drawn on a page, also
# hidden ones, so the Engine, fault code and DPF screens share one page of 57 models and each shows blank pictures
# where another draws; an image archive under 1,015,000 bytes; a description under 100,000 bytes.
#
# The page is a large dial on the left and nine tiles beside it, in three rows. A tile is a small ring gauge with the
# value's icon in it (the icon is on the caption's picture), the caption and the number. On the fault screen the dial is
# a sign with the number of codes, and the first and last row of tiles are the engine's and the gearbox's codes. On the
# DPF screen the upper two rows are the filter's drawing. panel/gauges.py draws all of it.
#
# Numbers are drawn as pairs of characters: a value is two models, each showing one of 169 pictures ("14" + ".2",
# "95" + "0 ", "--"), in two colours. The dial's number is centred: one with an odd number of characters takes its
# pictures from a second set, half a character to the side. Fault codes are three pairs of hex digits.
#
# usage: python layout.py OUT_DIR      writes OUT_DIR/NbtDash.xml and the pictures, and page/plan.hpp
import io
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT / "tools/build"))
sys.path.insert(0, str(ROOT / "platform/wrapper-page/panel"))
from PIL import Image, ImageDraw  # noqa: E402
from draw import font, WHITE, GRAY  # noqa: E402
import gauges  # noqa: E402
from gauges import AMBER, ARCS, GREEN, RED, TRACK  # noqa: E402
from wrapper_panel import Panel  # noqa: E402
from option_pages import OptionPages  # noqa: E402

COLOURS = (WHITE, RED)          # a value in its normal colour, or red past its warning limit
ALPHA = " 0123456789-."          # the characters of a value pair, in the order of their picture numbers
HEX = "0123456789ABCDEF"
STATUS = ("ACTIVE", "STORED", "PENDING")

# the values the Engine screen can show, in the page's order (page/model.hpp has the same list)
KEYS = [
    ("coolant", "COOLANT", "°C"), ("engine_oil", "ENGINE OIL", "°C"), ("gear_oil", "GEARBOX OIL", "°C"),
    ("boost", "BOOST", "bar"), ("intake", "INTAKE AIR", "°C"), ("oil_press", "OIL PRESSURE", "bar"),
    ("torque", "TORQUE", "Nm"), ("rail", "RAIL", "MPa"), ("battery", "BATTERY", "%"), ("outside", "OUTSIDE", "°C"),
    ("range", "RANGE", "km"), ("cabin", "CABIN", "°C"),
]
# the DPF screen's values, numbered on from KEYS
DPF_KEYS = [("soot", "DPF SOOT", "g"), ("dpf_dp", "PRESSURE", "hPa"), ("dpf_km", "SINCE REGEN", "km"),
            ("exhaust", "EXHAUST IN", "°C")]

# picture numbers (each archive belongs to its plugin; kept away from the F10 dashboard's 56000 to 58999)
DIVIDER, RULE = 61000, 61011   # the lines; RULE - 1 blank
HINT = 61021           # the fault screen's words at the bottom; HINT - 1 blank
SIGN = 61101           # the dial as a sign (SIGNS); SIGN - 1 blank
DIAL = 61200           # + colour * 32 + level (0 to 30); amber and red only from WARN on, also below
DIAL_CAPTION = 61400   # + key * 2 + guess; - 1 blank
CAPTION = 61450        # + key * 2 + guess; - 1 blank
CODE = 61490           # a code's tile: + 0 active, 1 stored, 2 pending
RING = 61501           # + colour * 32 + level (0 to 24); - 1 blank
SHELL = 61611          # the filter, + 1 regenerating; - 1 blank
RICH = {SHELL + 1}     # pictures whose glow a palette would lose (build.py)
CORE = 61621           # its honeycomb, + colour * 16 + level (0 to 12); - 1 blank
PAIR = 62000           # + colour * 169 + a * 13 + b (a tile's number)
BIG = 62400            # the dial's number
BIG_FIRST = 62600      # half a character to the side: + one character (0 to 9, 10 for the minus)
BIG_SECOND = 62620     # + a * 11 + b (10: blank)
HEXPAIR = 63200        # + byte; HEXPAIR - 1 blank
ICON = 64990           # the toolbar buttons, in page/template.xml too: engine, fault codes, DPF
HEADER = 64500         # what a unit's scan gave: + state (0 not read, 1 no answer, 2 refused, 3 reading, 4 not reachable,
                       # 5 incomplete, 6 incomplete with codes, 10 + n codes, 75 more)
HEADER_BLANK = 64499
UNIT = 64601           # the unit's name before it: engine, gearbox; - 1 blank
UNIT_WIDTH = 108
REGEN, FAULTSUM = 64710, 64720   # + state; each - 1 blank (see plan.hpp)
STATUS_BLANK = 64699

DIAL_LEVELS, RING_LEVELS, CORE_LEVELS = 30, 24, 12
WARN = 0.65            # amber and red pictures are made from this share of a gauge on: no limit is lower (page/board.hpp)

FIRST = 199
COLUMNS = ((330, 560, 790), (232, 385, 538))   # the tiles, in the full layout and in the split screen
ROWS = (36, 146, 256)
TILE = (152, 84)
TILES = 9
CODES = 3

# OPTION > Settings (page/options.hpp has them from plan.hpp): the pages, their focus events, and the first id of each
# kind; ids 600 to 899 and states 50 to 58 are this app's option pages only
OPT = dict(
    settings=50, dashboard=51, about=52, developer=53, reboot_ask=54, rebooting=55, reader=56, off_ask=57, off_done=58,
    event=9050,            # + the page's number - 50
    choice_box=710, choice_action=810, choice_tick=620, choice_text=640,   # + the choice (12 values, then the DPF button)
    dashboard_line=606, about_line=660, about_lines=8, developer_line=670, reboot_line=677, rebooting_line=681,
    reader_list=683, off_line=685, off_done_line=689,
    dpf_button=103,        # the toolbar button in page/template.xml
    reboot_yes=851, restart=842, reset=844, off_yes=857,   # the raActions the plugin hears
)
FIRST_TEXT = 5   # 1 and 2: the app's name, 3 and 4: the fault list's titles (build.py)


def canvas(w, h):
    return Image.new("RGBA", (w, h))


def text(image, s, x, y, size, colour=WHITE, weight="Bold", anchor="ls"):
    ImageDraw.Draw(image).text((x, y), s, colour, font=font(size, weight), anchor=anchor)
    return image


def character(image, ch, x, height, size, colour):
    if ch != " ":
        text(image, "−" if ch == "-" else ch, x, height - 6, size, colour, anchor="ms")


def pairs(cell, height, size, colours=COLOURS, margin=0, width=None):
    """169 pictures of two characters per colour, each character centred in its cell"""
    for colour in colours:
        for a in ALPHA:
            for b in ALPHA:
                image = canvas(width or 2 * cell, height)
                # a decimal point sits close to the digit before it, and the digit after it follows closely
                first, second = cell // 2, cell + cell // 2
                if a == ".":
                    first, second = first - cell * 3 // 10, second - 2 * (cell * 3 // 10)
                elif b == ".":
                    first, second = first + cell * 11 // 20, second + cell // 4
                character(image, a, margin + first, height, size, colour)
                character(image, b, margin + second, height, size, colour)
                yield image


def shifted(cell, height, size, width):
    """the dial's number with an odd number of characters: first one alone, then one or two"""
    for ch in "0123456789-":
        image = canvas(width, height)
        character(image, ch, cell // 2 + cell, height, size, WHITE)
        yield image
    for _ in range(BIG_SECOND - BIG_FIRST - 11):
        yield None
    for a in "0123456789":
        for b in "0123456789 ":
            image = canvas(width, height)
            character(image, a, cell // 2, height, size, WHITE)
            character(image, b, cell + cell // 2, height, size, WHITE)
            yield image


def hexpairs(cell, height, size):
    for byte in range(256):
        image = canvas(2 * cell, height)
        for i, ch in enumerate(f"{byte:02X}"):
            text(image, ch, i * cell + cell // 2, height - 6, size, anchor="ms")
        yield image


STATUS_COLOURS = (RED, AMBER, "#9fb0c3")   # active, stored, pending


def code_tiles():
    """what stands round a fault code: its state in words and colour"""
    for words, colour in zip(STATUS, STATUS_COLOURS):
        image = canvas(*TILE)
        d = ImageDraw.Draw(image)
        d.rounded_rectangle([0, 1, 11 + font(17, "Bold").getlength(words) + 10, 21], 5, colour)
        text(image, words, 10, 17, 17, "#0b0e12")
        d.rounded_rectangle([0, 30, 3, 73], 2, colour)
        yield image


def label(image, name, unit, x, y, size, width):
    """the name and its unit in a darker gray, at most this wide"""
    while font(size, "Medium").getlength(f"{name} {unit}") > width:
        size -= 1
    text(image, name, x, y, size, "#b4bdc8", "Medium")
    text(image, unit, x + font(size, "Medium").getlength(name + " "), y, size, "#76818e", "Medium")


def captions():
    for key, name, unit in KEYS + DPF_KEYS:
        for guess in (False, True):
            image = canvas(*TILE)
            label(image, name, unit + (" ?" if guess else ""), 3, 17, 19, TILE[0] - 4)
            yield gauges.stamp(image, gauges.ICONS[key], 30, 54, 0.9)


def dial_captions():
    for key, name, unit in KEYS + DPF_KEYS[:1]:   # the DPF screen's dial is the soot
        for guess in (False, True):
            image = canvas(gauges.DIAL, gauges.DIAL)
            middle = gauges.DIAL // 2
            gauges.stamp(image, gauges.ICONS[key], middle, 60, 1.15, "#8fd0ff")
            text(image, name, middle, 160, 21, "#b4bdc8", "Medium", "ms")
            text(image, unit + (" ?" if guess else ""), middle, 184, 20, "#76818e", "Medium", "ms")
            yield image


# the dial as a sign: its colour, its sign, its words. The first five stand alone, the others leave room for the number
SIGNS = [
    ("wait", TRACK, gauges.lens, [("READING THE CAR", 20, WHITE), ("a moment", 18, GRAY)]),
    ("engine_off", TRACK, gauges.engine, [("START THE ENGINE", 20, WHITE), ("to read the car", 18, GRAY)]),
    ("scanning", TRACK, gauges.lens, [("READING", 20, WHITE), ("FAULT CODES", 20, WHITE)]),
    ("clean", GREEN, gauges.check, [("NO", 20, GREEN), ("FAULT CODES", 20, GREEN)]),
    ("partial", AMBER, gauges.warning, [("NOT ALL", 20, AMBER), ("COULD BE READ", 20, AMBER)]),
    ("one", AMBER, gauges.warning, [("FAULT CODE", 20, AMBER)]),
    ("some", AMBER, gauges.warning, [("FAULT CODES", 20, AMBER)]),
    ("many", AMBER, gauges.warning, [("FAULT CODES", 20, AMBER), ("OR MORE", 18, AMBER)]),
]


def signs():
    for name, colour, sign, lines in SIGNS:
        image = gauges.dial_words(colour, None, [])
        numbered = name in ("one", "some", "many")
        gauges.stamp(image, sign, gauges.DIAL // 2, 58 if numbered else 84, 1.1 if numbered else 1.9,
                     GRAY if colour == TRACK else colour)
        y = 160 if numbered else 146
        for words, size, tint in lines:
            text(image, words, gauges.DIAL // 2, y, size, tint, "Medium", "ms")
            y += 24
        yield image


def line(width, height, words, colour=WHITE):
    image = canvas(width, height)
    x = (width - font(20, "Medium").getlength(words) - 16) / 2
    ImageDraw.Draw(image).ellipse([x, height / 2 - 4, x + 8, height / 2 + 4], colour)
    return text(image, words, x + 16, height - 7, 20, colour, "Medium")


def headers(width, height):
    """(state, picture): what a unit's scan gave, the same for both units"""
    # 4: the head unit would not pass the request on; 5/6: the reply was cut or does not cover the asked statuses
    # (myNBT 1.3.0 only calls a whole, empty reply "no faults")
    states = {0: ("not read yet", GRAY), 1: ("no answer", AMBER), 2: ("refused the request", AMBER), 3: ("reading…", GRAY),
              4: ("not reachable", AMBER), 5: ("incomplete reply", AMBER), 6: ("incomplete, codes so far", AMBER)}
    for n in range(65):
        states[10 + n] = ("no fault codes" if n == 0 else f"{n} fault code{'s' if n > 1 else ''}", GREEN if n == 0 else WHITE)
    states[75] = ("more than 64 fault codes", WHITE)
    for state, (words, colour) in states.items():
        yield state, text(canvas(width, height), words, 0, height - 7, 20, colour, "Medium")


def hint(width, height):
    return text(canvas(width, height), "Read only, never cleared. Press again: more", 0, height - 6, 18, GRAY, "Medium")


class Layout:
    def __init__(self):
        self.panel = Panel(HERE.parent / "page/template.xml")
        self.next = FIRST
        self.models = {}

    def model(self, name, count=1):
        self.models[name] = self.next
        self.next += count
        return self.models[name]

    def place(self, model, image, full, split):
        p = self.panel
        p.split = False
        p.place(model, image, *full)
        p.split = True
        p.place(model, image, *split)
        p.split = False

    def build(self):
        p = self.panel
        dial, ring = gauges.DIAL, gauges.RING
        p.add(DIVIDER, [gauges.fade(2, 330, upright=True)])
        p.add(RULE - 1, [canvas(456, 2), gauges.fade(456, 2)])
        p.add(HINT - 1, [canvas(400, 24), hint(400, 24)])
        p.add(SIGN - 1, [canvas(dial, dial), *signs()])
        for colour, inks in enumerate(ARCS):
            for base, levels, draw in (
                    (DIAL + colour * 32, DIAL_LEVELS, gauges.dial), (RING + colour * 32, RING_LEVELS, gauges.ring),
                    (CORE + colour * 16, CORE_LEVELS, gauges.filter_core)):
                low = int(levels * WARN) if colour else 0
                p.add(base + low, [draw(i / levels, inks) for i in range(low, levels + 1)])
        p.add(RING - 1, [canvas(ring, ring)])
        p.add(CORE - 1, [canvas(*gauges.CORE)])
        p.add(SHELL - 1, [canvas(*gauges.FILTER), gauges.filter_shell(False), gauges.filter_shell(True)])
        p.add(DIAL_CAPTION - 1, [canvas(dial, dial), *dial_captions()])
        p.add(CAPTION - 1, [canvas(*TILE), *captions()])
        p.add(CODE, code_tiles())
        p.add(PAIR, pairs(22, 50, 40))
        p.add(BIG, pairs(38, 72, 64, (WHITE,), 19, 95))
        for i, image in enumerate(shifted(38, 72, 64, 95)):
            if image:
                p.add(BIG_FIRST + i, [image])
        p.add(HEXPAIR - 1, [canvas(44, 50), *hexpairs(22, 50, 40)])
        p.add(UNIT - 1, [canvas(UNIT_WIDTH, 30), *(text(canvas(UNIT_WIDTH, 30), unit, 0, 24, 24) for unit in ("ENGINE", "GEARBOX"))])
        p.add(HEADER_BLANK, [canvas(300 - UNIT_WIDTH, 30)])
        for state, image in headers(300 - UNIT_WIDTH, 30):
            p.add(HEADER + state, [image])
        p.add(STATUS_BLANK, [canvas(dial, 28)])
        p.add(REGEN, [line(dial, 28, w, c) for w, c in (("NOT REGENERATING", GRAY), ("REGENERATING", AMBER))])
        sums = [("FAULTS NOT READ", GRAY), ("NO FAULT CODES", GREEN)]
        sums += [(f"{n} FAULT CODE{'S' if n > 1 else ''}", AMBER) for n in range(1, 65)] + [("64+ FAULT CODES", AMBER)]
        sums += [("FAULT LIST INCOMPLETE", AMBER), ("NOT ALL UNITS READ", AMBER)]   # 67, 68
        p.add(FAULTSUM, [line(dial, 28, w, c) for w, c in sums])
        p.add(ICON, [engine_icon(), fault_icon(), dpf_icon()])

        def both(model, image, x, y, dx=0, dy=0):
            """the same place beside x, a pair for the two layouts"""
            self.place(model, image, (x[0] + dx, y + dy), (x[1] + dx, y + dy))

        left, tiles_x, top = (30, 2), (COLUMNS[0][0], COLUMNS[1][0]), 38
        both(self.model("divider"), DIVIDER, (290, 226), 20)
        both(self.model("hint"), HINT - 1, tiles_x, 346)
        # the dial, its icon and words, its number, and the line below it
        both(self.model("dial"), SIGN, left, top)
        both(self.model("dial_caption"), DIAL_CAPTION - 1, left, top)
        big = self.model("big", 2)
        for i in range(2):
            both(big + i, BIG, left, top, 15 + 76 * i, 68)   # a picture has half a character more on its left
        both(self.model("status"), STATUS_BLANK, left, 290)
        # the filter, over the upper two rows
        both(self.model("shell"), SHELL - 1, (408, 232), 26)
        both(self.model("core"), CORE - 1, (408, 232), 26, *gauges.CORE_AT)
        # the tiles: ring, caption with the icon, number
        tiles = self.model("tiles", 4 * TILES)
        for t in range(TILES):
            x, y = tuple(columns[t % 3] for columns in COLUMNS), ROWS[t // 3]
            both(tiles + 4 * t, RING - 1, x, y, 0, 24)
            both(tiles + 4 * t + 1, CAPTION - 1, x, y)
            for i in range(2):
                both(tiles + 4 * t + 2 + i, PAIR, x, y, 57 + 44 * i, 25)
        # the fault screen: a header and three codes per unit, in the first and the last row. A code's last two pairs are
        # its tile's number
        heads, rules = self.model("fault_headers", 2), self.model("rules", 2)
        first = self.model("fault_first", 2 * CODES)
        units = self.model("fault_units", 2)
        for u in range(2):
            y = ROWS[2 * u]
            both(units + u, UNIT - 1, tiles_x, y - 36)
            both(heads + u, HEADER_BLANK, tiles_x, y - 36, UNIT_WIDTH)
            both(rules + u, RULE - 1, tiles_x, y - 6)
            for c in range(CODES):
                both(first + u * CODES + c, HEXPAIR - 1, tuple(columns[c] for columns in COLUMNS), y, 13, 25)
        count = self.next - FIRST
        assert count <= 59, count   # 60 drawn per page; the host page tests take models 32 to 257
        return count

    def write_plan(self, count):
        m = self.models
        rows = [
            "// SPDX-License-Identifier: GPL-3.0-only",
            "// made by panel/layout.py: do not edit",
            "#ifndef APPS_NBT_DASH_PAGE_PLAN_HPP",
            "#define APPS_NBT_DASH_PAGE_PLAN_HPP",
            "",
            "namespace dash_page {",
            "struct Plan {",
            f"    enum {{ first = {FIRST}, models = {count}, tiles = {TILES}, codes = {CODES} }};",
            f"    enum {{ divider = {m['divider']}, hint = {m['hint']}, dial = {m['dial']}, dial_caption = {m['dial_caption']}, big = {m['big']},",
            f"           status = {m['status']}, shell = {m['shell']}, core = {m['core']}, tiles_first = {m['tiles']},",
            f"           fault_headers = {m['fault_headers']}, rules = {m['rules']}, fault_first = {m['fault_first']},",
            f"           fault_units = {m['fault_units']} }};",
            "    enum { " + ",\n           ".join(
                ", ".join(f"sign_{sign[0]} = {SIGN + i + j}" for j, sign in enumerate(SIGNS[i:i + 4]))
                for i in range(0, len(SIGNS), 4)) + " };",
            f"    enum {{ divider_image = {DIVIDER}, rule = {RULE}, hint_image = {HINT}, sign_blank = {SIGN - 1},",
            f"           level = {DIAL}, levels = {DIAL_LEVELS}, warn_percent = {round(WARN * 100)}, dial_words = {DIAL_CAPTION},",
            f"           caption = {CAPTION}, caption_blank = {CAPTION - 1}, code = {CODE},",
            f"           ring = {RING}, ring_blank = {RING - 1}, ring_levels = {RING_LEVELS}, colour_step = 32,",
            f"           shell_image = {SHELL}, core_image = {CORE}, core_levels = {CORE_LEVELS}, core_step = 16,",
            f"           pair = {PAIR}, pair_colour = 169, big_pair = {BIG}, big_first = {BIG_FIRST}, big_second = {BIG_SECOND},",
            f"           hexpair = {HEXPAIR}, hexpair_blank = {HEXPAIR - 1}, header = {HEADER}, header_blank = {HEADER_BLANK},",
            f"           unit = {UNIT}, unit_blank = {UNIT - 1},",
            f"           regen = {REGEN}, faultsum = {FAULTSUM}, status_blank = {STATUS_BLANK} }};",
            "};",
            "// OPTION > Settings (panel/layout.py OPT)",
            "struct OptionIds {",
            *(f"    enum {{ {', '.join(f'{k} = {v}' for k, v in list(OPT.items())[i:i + 5])} }};"
              for i in range(0, len(OPT), 5)),
            "};",
            f'static const char plan_alphabet[] = "{ALPHA}";',
            "}",
            "#endif",
            "",
        ]
        (HERE.parent / "page/plan.hpp").write_text("\n".join(rows), encoding="ascii")

    def fault_screens(self):
        """iDrive's own text screens for the fault list (page/fault_screen.hpp has the same ids): state 40 lists every
        unit and code with its description, state 41 shows the row pressed. Laid out as myNBT-iD4-Apps 1.3's fault
        memory screens (apps/fault-codes/page/page_layout.py): a Richtext list wraps a row over as many lines as its
        text needs, a pressed row runs a combined action that tells the page the row and then opens the detail."""
        app = self.panel.tree.getroot().find("pluginApp")
        actions, models, events, states = (app.find(k) for k in ("actions", "models", "events", "hmiStates"))

        def add(parent, tag, **attrs):
            return ET.SubElement(parent, tag, {k: str(v) for k, v in attrs.items()})

        add(models, "textIdModel", id=60, textId=3, preinst="false")   # "Fault codes"
        add(models, "textIdModel", id=61, textId=4, preinst="false")   # "Fault code"
        add(models, "raDataModel", id=62)                                # the heading: when read, how many
        add(models, "raListModel", id=63, modelType="Richtext")         # a row per unit and per code
        add(models, "raListModel", id=64, modelType="Richtext")         # the detail of one code
        pressed = add(add(actions, "combinedAction", id=450), "actions")
        add(pressed, "raAction", id=451)
        add(pressed, "hmiAction", id=452, target=41)
        add(actions, "hmiAction", id=540, target=40)
        add(actions, "hmiAction", id=541, target=41)
        add(events, "focusEvent", id=9040, target=40)
        add(events, "focusEvent", id=9041, target=41)
        # the list: Back returns to the Engine screen
        listing = add(states, "hmiState", id=40, textModel=60, text="Fault codes", parentId=10)
        rows = add(listing, "components")
        heading = add(rows, "label", id=70, model=62)
        add(add(heading, "properties"), "property", id=2, value="false")
        add(rows, "list", id=71, model=63, action=450)
        # the detail: no parent, so Back follows iDrive's history to the list; the whole width (property 24)
        detail = add(states, "hmiState", id=41, textModel=61, text="Fault code")
        add(add(detail, "properties"), "property", id=24, value=3)
        lines = add(add(detail, "components"), "list", id=72, model=64)
        add(add(lines, "properties"), "property", id=2, value="false")

    def option_pages(self):
        """OPTION > Settings: Screens (which values the Engine screen shows, the DPF button), About, Developer (reboot, the reader, switch off), as
        valinet's nbt-aacp and myNBT 1.3.3 put their settings behind iDrive's OPTION button. Every line the plugin
        fills (page/options.hpp) carries its words here too"""
        o = OptionPages(self.panel.tree.getroot(), FIRST_TEXT)
        self.options = o
        ev = lambda page: OPT["event"] + OPT[page] - 50
        o.option(700, 800, 600, "Settings", OPT["settings"])
        menu = o.state(OPT["settings"], 10, 601, "Settings", ev("settings"))
        o.opens(menu, 701, 801, 602, "Screens", OPT["dashboard"])
        o.opens(menu, 702, 802, 603, "About", OPT["about"])
        o.opens(menu, 703, 803, 604, "Developer", OPT["developer"])
        dash = o.state(OPT["dashboard"], OPT["settings"], 605, "Screens", ev("dashboard"))
        o.line(dash, 704, OPT["dashboard_line"], "The Engine screen shows the first ten ticked values.")
        names = [name.capitalize() for _, name, _ in KEYS] + ["DPF button (diesel only)"]
        for i, words in enumerate(names):
            o.checkbox(dash, OPT["choice_box"] + i, OPT["choice_action"] + i, OPT["choice_tick"] + i,
                       OPT["choice_text"] + i, words)
        about = o.state(OPT["about"], OPT["settings"], 607, "About", ev("about"))
        for i in range(OPT["about_lines"]):
            o.line(about, 730 + i, OPT["about_line"] + i)
        dev = o.state(OPT["developer"], OPT["settings"], 608, "Developer", ev("developer"))
        o.line(dev, 740, OPT["developer_line"])
        o.opens(dev, 741, 841, 671, "Reboot head unit", OPT["reboot_ask"])
        o.press(dev, 742, OPT["restart"], 672, "Restart the reader")
        o.opens(dev, 743, 843, 673, "Reader state and log", OPT["reader"])
        o.press(dev, 744, OPT["reset"], 674, "Reset settings")
        o.opens(dev, 745, 845, 675, "Switch NBT Dash off", OPT["off_ask"])
        ask = o.state(OPT["reboot_ask"], OPT["developer"], 676, "Reboot", ev("reboot_ask"))
        o.line(ask, 750, OPT["reboot_line"], "Reboot the head unit now?")
        o.opens(ask, 751, OPT["reboot_yes"], 678, "Yes", OPT["rebooting"])
        o.opens(ask, 752, 852, 679, "No", OPT["developer"])
        going = o.state(OPT["rebooting"], OPT["reboot_ask"], 680, "Reboot", ev("rebooting"))
        o.line(going, 753, OPT["rebooting_line"], "Rebooting ...")
        reader = o.state(OPT["reader"], OPT["developer"], 682, "Reader", ev("reader"))
        o.rich_list(reader, 754, OPT["reader_list"])
        off = o.state(OPT["off_ask"], OPT["developer"], 684, "Switch off", ev("off_ask"))
        o.line(off, 755, OPT["off_line"], "Switch NBT Dash off from the next start?")
        o.press(off, 756, OPT["off_yes"] - 1, 686, "Yes", OPT["off_done"])
        o.opens(off, 757, 860, 687, "No", OPT["developer"])
        done = o.state(OPT["off_done"], OPT["off_ask"], 688, "Switch off", ev("off_done"))
        o.line(done, 758, OPT["off_done_line"])

    def texts(self):
        """the text archive's lines past the app's name (build.py)"""
        return ["3=Fault codes", "4=Fault code", *self.options.archive_lines()]

    def generate(self, xml):
        count = self.build()
        self.write_plan(count)
        self.fault_screens()
        self.option_pages()
        yield from self.panel.save(xml)


def icon(draw):
    """a toolbar button's picture: white lines in the size and weight of iDrive's own toolbar icons. Drawn here, so it
    is on every head unit whatever pictures its software has. draw(line, dot) works in the picture's 57 x 51 pixels"""
    k = 8
    image = Image.new("L", (57 * k, 51 * k))
    d = ImageDraw.Draw(image)

    def line(*points):
        d.line([(x * k, y * k) for x, y in points], fill=255, width=5 * k // 2, joint="curve")

    def dot(x, y, r):
        d.ellipse([(x - r) * k, (y - r) * k, (x + r) * k, (y + r) * k], fill=255)

    draw(line, dot)
    alpha = image.resize((57, 51), Image.LANCZOS)
    white = Image.new("RGBA", alpha.size, "white")
    white.putalpha(alpha)
    return white


def engine_icon():
    """an engine in outline"""
    def draw(line, dot):
        body = [(17, 17), (34, 17), (38, 22), (42, 22), (42, 27), (46, 27), (46, 22), (50, 22), (50, 38), (46, 38),
                (46, 33), (42, 33), (42, 39), (25, 39), (20, 34), (13, 34), (13, 22), (17, 22)]
        line(*body, *body[:2])
        for part in (((25, 17), (25, 11)), ((19, 11), (31, 11)), ((13, 28), (7, 28)), ((7, 22), (7, 34))):
            line(*part)
    return icon(draw)


def fault_icon():
    """a warning triangle"""
    def draw(line, dot):
        corners = [(28.5, 9), (47, 41), (10, 41)]
        line(*corners, *corners[:2])
        line((28.5, 20), (28.5, 31))
        dot(28.5, 35.5, 1.7)
    return icon(draw)


def dpf_icon():
    """a filter in the exhaust: a can with a pipe on each side and particles in it"""
    def draw(line, dot):
        can = [(17, 14), (40, 14), (44, 19), (44, 32), (40, 37), (17, 37), (13, 32), (13, 19)]
        line(*can, *can[:2])
        line((5, 25.5), (13, 25.5))
        line((44, 25.5), (52, 25.5))
        for x, y in ((21, 21), (28.5, 21), (36, 21), (21, 30), (28.5, 30), (36, 30), (24.7, 25.5), (32.3, 25.5)):
            dot(x, y, 1.6)
    return icon(draw)


def app_name():
    return "NBT Dash"


if __name__ == "__main__":
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    pictures = list(Layout().generate(out / "NbtDash.xml"))
    if "--pictures" in sys.argv:   # each picture as a file too, for tools/page_preview.py
        (out / "pictures").mkdir(exist_ok=True)
        for image_id, data in pictures:
            (out / "pictures" / f"{image_id}.png").write_bytes(data)
    print(f"{len(pictures)} pictures, {sum(len(d) for _, d in pictures):,} bytes before the archive")
