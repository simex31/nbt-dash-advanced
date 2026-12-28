// SPDX-License-Identifier: GPL-3.0-only
// made by panel/layout.py: do not edit
#ifndef APPS_NBT_HUD_PAGE_PLAN_HPP
#define APPS_NBT_HUD_PAGE_PLAN_HPP

namespace hud_page {
// the page itself (panel/layout.py MAIN)
struct MainIds {
    enum { press = 21, on_tick = 610, state_line = 612 };
};
// HUD settings (panel/layout.py OPT)
struct OptionIds {
    enum { settings = 53, settings_event = 9053, about = 50, event = 9050, about_line = 660, about_lines = 6, config = 51, config_event = 9051, config_line = 670, config_lines = 2, gear_a = 841, gear_b = 842, gear_c = 843, gear_a_tick = 680, gear_b_tick = 681, gear_c_tick = 682, gear_none = 845, gear_none_tick = 684, gear_left = 846, gear_left_tick = 683, bar_rpm = 52, bar_rpm_event = 9052, bar_rpm_pick = 851, bar_rpm_tick = 685 };
};
}
#endif
