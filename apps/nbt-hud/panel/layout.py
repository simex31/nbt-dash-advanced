# SPDX-License-Identifier: GPL-3.0-only
# nbt-hud's iDrive page, a list page as BMW's own (a plain hmiState: iDrive draws the frame with the controller's arrows
# and fits it to the split screen): a checkbox for the HUD rpm, a line with what nbt_hud is doing and the
# entries Layout, Display options, Diagnostics and About. Writes the iDrive description (NbtHud.xml) and page/plan.hpp with the same numbers for the page code.
#
# usage: python layout.py OUT_DIR      writes OUT_DIR/NbtHud.xml, and page/plan.hpp
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT / "tools/build"))
sys.path.insert(0, str(ROOT / "platform/wrapper-page/panel"))
from PIL import Image  # noqa: E402
from wrapper_panel import Panel  # noqa: E402
from option_pages import OptionPages  # noqa: E402

# the page has no pictures of its own; one clear pixel keeps its picture archive from being empty. Its number is away
# from NBT Dash's 61000 to 64799 and the F10 dashboard's 56000 to 58999
CLEAR = 65000

# the page itself, state 10: the HUD rpm's checkbox (action 21, the platform's button), the state line and four entries
MAIN = dict(press=21, on_tick=610, state_line=612)

# the pages below it (page/hud_screen.hpp has them from plan.hpp): Layout (what the HUD shows beside the rpm), Display options
# with Max rpm (one checkbox for each of BAR_RPM), Diagnostics with Area test and Navigation log, and About: each its
# state, its focus event, its grey lines, its actions and its ticks
OPT = dict(layout=51, layout_event=9051, gear_none=845, gear_a=841, gear_b=842, gear_c=843, gear_d=846,
           gear_none_tick=684, gear_a_tick=680, gear_b_tick=681, gear_c_tick=682, gear_d_tick=688,
           display=56, display_event=9056, lever=847, lever_tick=689,
           bar_rpm=52, bar_rpm_event=9052, bar_rpm_pick=851, bar_rpm_tick=685,
           diagnostics=53, diagnostics_event=9053, bar_ack=844, bar_ack_tick=683, confirm_line=670, confirm_lines=2,
           cluster_line=690, cluster_lines=3,
           areas=54, areas_event=9054, area_count=3, area_pick=861, area_tick=620, area_line=625, area_lines=2,
           nav=55, nav_event=9055, nav_pick=871, nav_tick=640, nav_line=641, nav_lines=2,
           about=50, event=9050, about_line=660, about_lines=6)
AREAS = ("1: wide area on frame 1 (15, 16)", "2: wide area on frame 3 (15, 16)", "3: scan areas (01 to 3F)")   # as area_test.hpp
BAR_RPM = (6000, 7000, 8000)   # as bar_rpm.hpp
FIRST_TEXT = 3   # 1 and 2: the app's name (build.py)

class Layout:
    def __init__(self):
        self.panel = Panel(HERE.parent / "page/template.xml")

    def main_page(self, o):
        state = next(s for s in o.states if s.get("id") == o.page)
        rows = state.find("components")
        o.checkbox(rows, 710, MAIN["press"], MAIN["on_tick"], 611, "Engine speed in HUD")
        o.line(rows, 711, MAIN["state_line"], grey=False)
        for i, (key, model, words) in enumerate((("layout", 600, "Layout"), ("display", 605, "Display options"),
                                                 ("diagnostics", 616, "Diagnostics"), ("about", 613, "About"))):
            o.opens(rows, 700 + i, 800 + i, model, words, OPT[key])

    def write_plan(self):
        rows = [
            "// SPDX-License-Identifier: GPL-3.0-only",
            "// made by panel/layout.py: do not edit",
            "#ifndef APPS_NBT_HUD_PAGE_PLAN_HPP",
            "#define APPS_NBT_HUD_PAGE_PLAN_HPP",
            "",
            "namespace hud_page {",
            "// the page itself (panel/layout.py MAIN)",
            "struct MainIds {",
            f"    enum {{ {', '.join(f'{k} = {v}' for k, v in MAIN.items())} }};",
            "};",
            "// the pages below it (panel/layout.py OPT)",
            "struct OptionIds {",
            f"    enum {{ {', '.join(f'{k} = {v}' for k, v in OPT.items())} }};",
            "};",
            "}",
            "#endif",
            "",
        ]
        (HERE.parent / "page/plan.hpp").write_text("\n".join(rows), encoding="ascii")

    def option_pages(self):
        """the pages the main page opens: Layout, Display options (D, S or M; Max rpm), Diagnostics (the bar's
        confirmation, area_test.hpp, nav_log.hpp and which cluster was recognised) and About (version, who built it,
        credits). page/hud_screen.hpp fills the lines and the ticks"""
        o = OptionPages(self.panel.tree.getroot(), FIRST_TEXT)
        self.options = o
        self.main_page(o)
        layout = o.state(OPT["layout"], 10, 601, "Layout", OPT["layout_event"])
        for i, (key, words) in enumerate((("gear_none", "No gear"),
                                          ("gear_a", "Text: gear above rpm"),
                                          ("gear_b", "Large: gear beside rpm"),
                                          ("gear_c", "Dial: round rpm dial"),
                                          ("gear_d", "Sport: M-style rev band"))):
            o.checkbox(layout, 740 + i, OPT[key], OPT[key + "_tick"], 650 + i, words)
        display = o.state(OPT["display"], 10, 602, "Display options", OPT["display_event"])
        o.checkbox(display, 745, OPT["lever"], OPT["lever_tick"], 655, "D, S or M with the gear")
        o.opens(display, 704, 804, 604, "Max rpm", OPT["bar_rpm"])
        bar = o.state(OPT["bar_rpm"], OPT["display"], 606, "Max rpm", OPT["bar_rpm_event"])
        for i, rpm in enumerate(BAR_RPM):
            o.checkbox(bar, 760 + i, OPT["bar_rpm_pick"] + i, OPT["bar_rpm_tick"] + i, 695 + i, f"{rpm} rpm")
        # the whole width: the confirmation's lines do not fit beside the menu
        diagnostics = o.state(OPT["diagnostics"], 10, 603, "Diagnostics", OPT["diagnostics_event"], wide=True)
        o.checkbox(diagnostics, 746, OPT["bar_ack"], OPT["bar_ack_tick"], 656, "Bar with confirmation")
        for i in range(OPT["confirm_lines"]):
            o.line(diagnostics, 750 + i, OPT["confirm_line"] + i)
        o.opens(diagnostics, 705, 805, 608, "Area test", OPT["areas"])
        o.opens(diagnostics, 706, 806, 614, "Navigation log", OPT["nav"])
        for i in range(OPT["cluster_lines"]):   # which cluster the service recognised, and its HUD
            o.line(diagnostics, 707 + i, OPT["cluster_line"] + i)
        areas = o.state(OPT["areas"], OPT["diagnostics"], 609, "Area test", OPT["areas_event"], wide=True)
        for i, words in enumerate(AREAS):
            o.checkbox(areas, 770 + i, OPT["area_pick"] + i, OPT["area_tick"] + i, 630 + i, words)
        for i in range(OPT["area_lines"]):
            o.line(areas, 775 + i, OPT["area_line"] + i)
        nav = o.state(OPT["nav"], OPT["diagnostics"], 615, "Navigation log", OPT["nav_event"], wide=True)
        o.checkbox(nav, 780, OPT["nav_pick"], OPT["nav_tick"], 643, "Log the navigation's messages")
        for i in range(OPT["nav_lines"]):
            o.line(nav, 781 + i, OPT["nav_line"] + i)
        about = o.state(OPT["about"], 10, 607, "About NBT HUD", OPT["event"], wide=True)
        for i in range(OPT["about_lines"]):
            o.line(about, 730 + i, OPT["about_line"] + i)

    def texts(self):
        """the text archive's lines past the app's name (build.py)"""
        return self.options.archive_lines()

    def generate(self, xml):
        self.panel.add(CLEAR, [Image.new("RGBA", (1, 1))])
        self.write_plan()
        self.option_pages()
        yield from self.panel.save(xml)


def app_name():
    return "NBT HUD"


if __name__ == "__main__":
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    pictures = list(Layout().generate(out / "NbtHud.xml"))
    print(f"{len(pictures)} picture")
