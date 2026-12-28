# SPDX-License-Identifier: GPL-3.0-only
# nbt-hud's iDrive page: a title, one line with what nbt_hud is doing and one with the HUD rpm switch, in the full
# 1024 px layout and in iDrive's 690 px split screen. Writes the iDrive description (NbtHud.xml), yields the pictures
# for the image archive, and writes page/plan.hpp with the same numbers for the page code.
#
# usage: python layout.py OUT_DIR      writes OUT_DIR/NbtHud.xml and the pictures, and page/plan.hpp
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT / "tools/build"))
sys.path.insert(0, str(ROOT / "platform/wrapper-page/panel"))
from PIL import Image, ImageDraw  # noqa: E402
from draw import font, WHITE, GRAY  # noqa: E402
from wrapper_panel import Panel  # noqa: E402
from option_pages import OptionPages  # noqa: E402

AMBER, RED, GREEN = "#f5b041", "#ee5252", "#5fcf80"

# picture numbers: away from NBT Dash's 61000 to 64799 and the F10 dashboard's 56000 to 58999
TITLE = 65000
STATE = 65100        # + apps/nbt-hud/codes.hpp's code
SWITCH = 65200       # + 0 off, 1 on
FIRST = 200
WIDTH = 640          # fits the split screen at x 30

# OPTION > HUD settings (page/hud_screen.hpp has them from plan.hpp): the menu, and its pages Config, Bar max rpm (one
# checkbox for each of BAR_RPM) and About: each its state, its focus event, its grey lines, its actions and its ticks
OPT = dict(settings=53, settings_event=9053,
           about=50, event=9050, about_line=660, about_lines=6,
           config=51, config_event=9051, config_line=670, config_lines=2,
           gear_a=841, gear_b=842, gear_c=843, bar_ack=844, gear_a_tick=680, gear_b_tick=681, gear_c_tick=682,
           bar_ack_tick=683, gear_none=845, gear_none_tick=684,
           bar_rpm=52, bar_rpm_event=9052, bar_rpm_pick=851, bar_rpm_tick=685)
BAR_RPM = (6000, 7000, 8000)   # as bar_rpm.hpp
FIRST_TEXT = 3   # 1 and 2: the app's name (build.py)

# what each code of codes.hpp says, in its order
STATES = [
    ("THE HUD SERVICE IS NOT RUNNING", GRAY),
    ("STARTING", GRAY),
    ("LISTENING ONLY: NOTHING IS SENT", WHITE),
    ("SHOWING THE ENGINE SPEED IN THE HUD", GREEN),
    ("WAITING: THE PHONE GUIDES", AMBER),
    ("WAITING: THE IDRIVE NAVIGATION DRAWS", AMBER),
    ("WAITING: NO ENGINE SPEED FROM THE CAR YET", AMBER),
    ("WAITING: THE ENGINE SPEED STOPPED COMING", AMBER),
    ("STOPPED: THE CLUSTER REFUSES THE HUD FIELDS", RED),
    ("WAITING: NO MOST LINK", AMBER),
    ("STOPPED", GRAY),
    ("WAITING: IDRIVE IS RESTARTING", AMBER),
    ("NO ANSWER FROM THE HUD: IT MAY SHOW NOTHING", AMBER),
]
SWITCHES = [("HUD RPM OFF  ·  THE BUTTON SWITCHES IT ON", GRAY),
            ("HUD RPM ON  ·  THE BUTTON SWITCHES IT OFF", WHITE)]


def line(words, colour, height=34, size=28, weight="Medium"):
    image = Image.new("RGBA", (WIDTH, height))
    ImageDraw.Draw(image).text((0, height - 7), words, colour, font=font(size, weight), anchor="ls")
    return image


class Layout:
    def __init__(self):
        self.panel = Panel(HERE.parent / "page/template.xml")
        self.models = {}

    def build(self):
        p = self.panel
        p.add(TITLE, [line("ENGINE SPEED IN THE HEAD-UP DISPLAY", WHITE, 44, 36, "Bold")])
        p.add(STATE, [line(w, c) for w, c in STATES])
        p.add(SWITCH, [line(w, c, 30, 24) for w, c in SWITCHES])
        for i, (name, image, y) in enumerate((("title", TITLE, 40), ("state", STATE, 130), ("switch", SWITCH, 200))):
            model = FIRST + i
            self.models[name] = model
            for split in (False, True):
                p.split = split
                p.place(model, image, 30, y)
            p.split = False
        return len(self.models)

    def write_plan(self, count):
        m = self.models
        rows = [
            "// SPDX-License-Identifier: GPL-3.0-only",
            "// made by panel/layout.py: do not edit",
            "#ifndef APPS_NBT_HUD_PAGE_PLAN_HPP",
            "#define APPS_NBT_HUD_PAGE_PLAN_HPP",
            "",
            "namespace hud_page {",
            "struct Plan {",
            f"    enum {{ first = {FIRST}, models = {count}, title = {m['title']}, state = {m['state']}, "
            f"switch_line = {m['switch']} }};",
            f"    enum {{ title_image = {TITLE}, state_image = {STATE}, states = {len(STATES)}, switch_image = {SWITCH} }};",
            "};",
            "// OPTION > HUD settings (panel/layout.py OPT)",
            "struct OptionIds {",
            f"    enum {{ {', '.join(f'{k} = {v}' for k, v in OPT.items())} }};",
            "};",
            "}",
            "#endif",
            "",
        ]
        (HERE.parent / "page/plan.hpp").write_text("\n".join(rows), encoding="ascii")

    def option_pages(self):
        """OPTION > HUD settings, a menu as NBT Dash's Settings: Config (the gear in the HUD, the bar's confirmation), Bar
        max rpm (the rpm of a full bar) and About (version, who built it, credits). page/hud_screen.hpp fills the lines
        and the ticks"""
        o = OptionPages(self.panel.tree.getroot(), FIRST_TEXT)
        self.options = o
        o.option(700, 800, 600, "HUD settings", OPT["settings"])
        menu = o.state(OPT["settings"], 10, 601, "HUD settings", OPT["settings_event"])
        for i, (key, words) in enumerate((("config", "Config"), ("bar_rpm", "Bar max rpm"), ("about", "About"))):
            o.opens(menu, 701 + i, 801 + i, 602 + i, words, OPT[key])
        config = o.state(OPT["config"], OPT["settings"], 605, "Config", OPT["config_event"])
        for i, (key, words) in enumerate((("gear_none", "No gear"),
                                          ("gear_a", "Gear A: as text, D4 with small rpm"),
                                          ("gear_b", "Gear B: large, in the arrow's place"),
                                          ("gear_c", "Gear C: in a round rpm dial"),
                                          ("bar_ack", "Bar with confirmation"))):
            o.checkbox(config, 741 + i, OPT[key], OPT[key + "_tick"], 690 + i, words)
        for i in range(OPT["config_lines"]):
            o.line(config, 750 + i, OPT["config_line"] + i)
        bar = o.state(OPT["bar_rpm"], OPT["settings"], 606, "Bar max rpm", OPT["bar_rpm_event"])
        for i, rpm in enumerate(BAR_RPM):
            o.checkbox(bar, 760 + i, OPT["bar_rpm_pick"] + i, OPT["bar_rpm_tick"] + i, 695 + i, f"{rpm} rpm")
        about = o.state(OPT["about"], OPT["settings"], 607, "About NBT HUD", OPT["event"])
        for i in range(OPT["about_lines"]):
            o.line(about, 730 + i, OPT["about_line"] + i)

    def texts(self):
        """the text archive's lines past the app's name (build.py)"""
        return self.options.archive_lines()

    def generate(self, xml):
        count = self.build()
        self.write_plan(count)
        self.option_pages()
        yield from self.panel.save(xml)


def app_name():
    return "NBT HUD"


if __name__ == "__main__":
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    pictures = list(Layout().generate(out / "NbtHud.xml"))
    if "--pictures" in sys.argv:
        (out / "pictures").mkdir(exist_ok=True)
        for image_id, data in pictures:
            (out / "pictures" / f"{image_id}.png").write_bytes(data)
    print(f"{len(pictures)} pictures, {sum(len(d) for _, d in pictures):,} bytes before the archive")
