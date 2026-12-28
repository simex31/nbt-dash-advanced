// SPDX-License-Identifier: GPL-3.0-only
// made by panel/layout.py: do not edit
#ifndef APPS_NBT_DASH_PAGE_PLAN_HPP
#define APPS_NBT_DASH_PAGE_PLAN_HPP

namespace dash_page {
struct Plan {
    enum { first = 199, models = 57, tiles = 9, codes = 3 };
    enum { divider = 199, hint = 200, dial = 201, dial_caption = 202, big = 203,
           status = 205, shell = 206, core = 207, tiles_first = 208,
           fault_headers = 244, rules = 246, fault_first = 248,
           fault_units = 254 };
    enum { sign_wait = 61101, sign_engine_off = 61102, sign_scanning = 61103, sign_clean = 61104,
           sign_partial = 61105, sign_one = 61106, sign_some = 61107, sign_many = 61108 };
    enum { divider_image = 61000, rule = 61011, hint_image = 61021, sign_blank = 61100,
           level = 61200, levels = 30, warn_percent = 65, dial_words = 61400,
           caption = 61450, caption_blank = 61449, code = 61490,
           ring = 61501, ring_blank = 61500, ring_levels = 24, colour_step = 32,
           shell_image = 61611, core_image = 61621, core_levels = 12, core_step = 16,
           pair = 62000, pair_colour = 169, big_pair = 62400, big_first = 62600, big_second = 62620,
           hexpair = 63200, hexpair_blank = 63199, header = 64500, header_blank = 64499,
           unit = 64601, unit_blank = 64600,
           regen = 64710, faultsum = 64720, status_blank = 64699 };
};
// OPTION > Settings (panel/layout.py OPT)
struct OptionIds {
    enum { settings = 50, dashboard = 51, about = 52, developer = 53, reboot_ask = 54 };
    enum { rebooting = 55, reader = 56, off_ask = 57, off_done = 58, event = 9050 };
    enum { choice_box = 710, choice_action = 810, choice_tick = 620, choice_text = 640, dashboard_line = 606 };
    enum { about_line = 660, about_lines = 8, developer_line = 670, reboot_line = 677, rebooting_line = 681 };
    enum { reader_list = 683, off_line = 685, off_done_line = 689, dpf_button = 103, reboot_yes = 851 };
    enum { restart = 842, reset = 844, off_yes = 857 };
};
static const char plan_alphabet[] = " 0123456789-.";
}
#endif
