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
    enum { settings = 53, settings_event = 9053, cluster_line = 690, cluster_lines = 3, about = 50, event = 9050, about_line = 660, about_lines = 6, config = 51, config_event = 9051, config_line = 670, config_lines = 2, gear_a = 841, gear_b = 842, gear_c = 843, gear_d = 846, bar_ack = 844, gear_a_tick = 680, gear_b_tick = 681, gear_c_tick = 682, gear_d_tick = 688, bar_ack_tick = 683, lever = 847, lever_tick = 689, gear_none = 845, gear_none_tick = 684, bar_rpm = 52, bar_rpm_event = 9052, bar_rpm_pick = 851, bar_rpm_tick = 685, areas = 54, areas_event = 9054, area_count = 3, area_pick = 861, area_tick = 620, area_line = 625, area_lines = 2, nav = 55, nav_event = 9055, nav_pick = 871, nav_tick = 640, nav_line = 641, nav_lines = 2 };
};
}
#endif
