// SPDX-License-Identifier: GPL-3.0-only
// The view: which installed picture each of the page's 57 models shows, from the Model. The Engine, fault code and
// DPF screens share the models (iDrive draws at most 60 images on a page); each draws blank pictures where another
// draws. A dial on the left, nine tiles beside it; numbers are two models of character pairs (panel/layout.py).
#ifndef APPS_NBT_DASH_PAGE_BOARD_HPP
#define APPS_NBT_DASH_PAGE_BOARD_HPP

#include "apps/nbt-dash/page/model.hpp"
#include "apps/nbt-dash/page/plan.hpp"

namespace dash_page {

// how a value is written and how its gauge runs, in tenths: decimals, the gauge's two ends, where it turns amber and
// where red, digits too (indicative only; BMW publishes no limits for these)
struct Style {
    unsigned char decimals;
    int low, high, amber, red;
};

enum { kNoLimit = 0x7FFFFFFF };

inline Style style(Key key, bool diesel) {
    switch (key) {
    case kCoolant: { Style s = {0, 400, 1200, 1080, 1150}; return s; }
    case kEngineOil: { Style s = {0, 400, 1500, 1300, 1400}; return s; }
    case kGearOil: { Style s = {0, 400, 1350, 1150, 1250}; return s; }
    case kIntake: { Style s = {0, -100, 800, 600, 700}; return s; }
    case kBoost: { Style s = {1, 0, 25, kNoLimit, kNoLimit}; return s; }
    case kOilPress: { Style s = {1, 0, 60, kNoLimit, kNoLimit}; return s; }
    case kTorque: { Style s = {0, 0, 8000, kNoLimit, kNoLimit}; return s; }
    case kRail: { Style s = {0, 0, diesel ? 2000 : 250, kNoLimit, kNoLimit}; return s; }   // MPa
    case kBattery: { Style s = {0, 0, 1000, kNoLimit, kNoLimit}; return s; }
    case kOutside: case kCabin: { Style s = {0, key == kCabin ? 0 : -200, 400, kNoLimit, kNoLimit}; return s; }
    case kRange: { Style s = {0, 0, 9000, kNoLimit, kNoLimit}; return s; }
    case kSoot: { Style s = {1, 0, 500, 350, 450}; return s; }
    case kDpfDp: { Style s = {0, 0, 3000, kNoLimit, kNoLimit}; return s; }
    case kDpfKm: { Style s = {0, 0, 10000, kNoLimit, kNoLimit}; return s; }
    case kExhaust: { Style s = {0, 0, 8000, kNoLimit, kNoLimit}; return s; }
    default: { Style s = {0, 0, 1000, kNoLimit, kNoLimit}; return s; }
    }
}

// 0 normal, 1 amber, 2 red
inline unsigned gaugeColour(const Shown& v, const Style& s) { return v.tenths >= s.red ? 2 : v.tenths >= s.amber ? 1 : 0; }

// how far a gauge of this many steps is filled; the first step shows as soon as the value is above its low end
inline unsigned gaugeLevel(const Shown& v, const Style& s, unsigned levels) {
    if (!v.ok || v.tenths <= s.low) return 0;
    if (v.tenths >= s.high) return levels;
    const unsigned level = unsigned((int64_t(v.tenths - s.low) * levels + (s.high - s.low) / 2) / (s.high - s.low));
    return level ? level : 1;
}

// four characters, right-aligned: "14.2", " 1.8", " 950", "  --"
inline void format4(const Shown& v, unsigned decimals, char out[5]) {
    if (!v.ok) { memcpy(out, "  --", 5); return; }
    if (decimals && v.tenths > -100 && v.tenths < 1000) {
        const int a = v.tenths < 0 ? -v.tenths : v.tenths;   // 0 to 999
        char body[16];
        const int n = snprintf(body, sizeof body, "%s%d.%d", v.tenths < 0 ? "-" : "", a / 10, a % 10);
        memset(out, ' ', 4);
        memcpy(out + 4 - n, body, size_t(n));            // n is 3 or 4
        out[4] = 0;
        return;
    }
    int whole = v.tenths >= 0 ? (v.tenths + 5) / 10 : -((-v.tenths + 5) / 10);
    if (whole > 9999) whole = 9999;
    if (whole < -999) whole = -999;
    char body[16];
    const int n = snprintf(body, sizeof body, "%d", whole);   // 1 to 4 characters
    memset(out, ' ', 4);
    memcpy(out + 4 - n, body, size_t(n));
    out[4] = 0;
}

inline unsigned glyph(char c) {
    const char* at = strchr(plan_alphabet, c);
    return at && c ? unsigned(at - plan_alphabet) : 0;
}

inline unsigned pairImage(unsigned base, unsigned colour, char a, char b) {
    return base + colour * Plan::pair_colour + glyph(a) * 13 + glyph(b);
}

class Board {
public:
    enum { kCount = Plan::models };

    // ids[i] is the picture of model Plan::first + i
    static void draw(const Model& m, unsigned* ids) {
        blank(ids);
        if (m.screen() == Model::kFaults && m.carKnown() && !m.engineWait()) faults(m, ids);
        else if (m.screen() == Model::kDpf && !m.idriveOnly()) dpf(m, ids);
        else engine(m, ids);
    }

    // the empty page: what the description installs
    static void blank(unsigned* ids) {
        at(ids, Plan::divider) = Plan::divider_image;
        at(ids, Plan::hint) = Plan::hint_image - 1;
        at(ids, Plan::dial) = Plan::sign_wait;
        at(ids, Plan::dial_caption) = Plan::dial_words - 1;
        for (unsigned i = 0; i < 2; ++i) at(ids, Plan::big + i) = Plan::big_pair;   // two blanks: "  "
        at(ids, Plan::status) = Plan::status_blank;
        at(ids, Plan::shell) = Plan::shell_image - 1;
        at(ids, Plan::core) = Plan::core_image - 1;
        for (unsigned t = 0; t < unsigned(Plan::tiles); ++t) {
            const unsigned tile = Plan::tiles_first + 4 * t;
            at(ids, tile) = Plan::ring_blank;
            at(ids, tile + 1) = Plan::caption_blank;
            at(ids, tile + 2) = at(ids, tile + 3) = Plan::pair;
        }
        for (unsigned u = 0; u < 2; ++u) {
            at(ids, Plan::fault_units + u) = Plan::unit_blank;
            at(ids, Plan::fault_headers + u) = Plan::header_blank;
            at(ids, Plan::rules + u) = Plan::rule - 1;
        }
        for (unsigned c = 0; c < 2u * Plan::codes; ++c) at(ids, Plan::fault_first + c) = Plan::hexpair_blank;
    }

private:
    static unsigned& at(unsigned* ids, unsigned model) { return ids[model - Plan::first]; }

    static unsigned caption(const Shown& v, Key key) { return 2 * key + (v.guess ? 1 : 0); }

    static void tile(const Model& m, unsigned* ids, unsigned t, Key key) {
        const Shown v = m.get(key);
        const Style s = style(key, m.diesel());
        const unsigned tile = Plan::tiles_first + 4 * t, colour = v.ok ? gaugeColour(v, s) : 0;
        at(ids, tile) = Plan::ring + colour * Plan::colour_step + gaugeLevel(v, s, Plan::ring_levels);
        at(ids, tile + 1) = Plan::caption + caption(v, key);
        // the number starts right beside the ring
        char text[5], left[5] = "    ";
        format4(v, s.decimals, text);
        const char* p = text;
        while (*p == ' ') ++p;
        memcpy(left, p, strlen(p));
        at(ids, tile + 2) = pairImage(Plan::pair, colour == 2 ? 1 : 0, left[0], left[1]);
        at(ids, tile + 3) = pairImage(Plan::pair, colour == 2 ? 1 : 0, left[2], left[3]);
    }

    // the dial's number, centred: format4's characters without the blanks before them
    static void centred(unsigned* ids, const char* text) {
        while (*text == ' ') ++text;
        const unsigned n = unsigned(strlen(text));
        unsigned& one = at(ids, Plan::big);
        unsigned& two = at(ids, Plan::big + 1);
        if (n == 4 || (n == 3 && text[1] == '.')) {              // "14.2"; "1.8" is narrow enough as "1." "8 "
            one = pairImage(Plan::big_pair, 0, text[0], text[1]);
            two = pairImage(Plan::big_pair, 0, text[2], n == 4 ? text[3] : ' ');
        } else if (n == 2) {
            one = pairImage(Plan::big_pair, 0, ' ', text[0]);
            two = pairImage(Plan::big_pair, 0, text[1], ' ');
        } else if (n == 3) {
            one = Plan::big_first + (text[0] == '-' ? 10 : unsigned(text[0] - '0'));
            two = Plan::big_second + unsigned(text[1] - '0') * 11 + unsigned(text[2] - '0');
        } else if (n == 1) {
            two = Plan::big_second + unsigned(text[0] - '0') * 11 + 10;
        }
    }

    static void dial(const Model& m, unsigned* ids, Key key) {
        const Shown v = m.get(key);
        const Style s = style(key, m.diesel());
        at(ids, Plan::dial) = Plan::level + (v.ok ? gaugeColour(v, s) : 0) * Plan::colour_step + gaugeLevel(v, s, Plan::levels);
        at(ids, Plan::dial_caption) = Plan::dial_words + caption(v, key);
        char text[5];
        format4(v, s.decimals, text);
        centred(ids, text);
    }

    // the ticked values: the first on the dial, the others on the tiles. The dial says what the page waits for while
    // only iDrive's values are on show
    static void engine(const Model& m, unsigned* ids) {
        Key keys[1 + Plan::tiles];
        const unsigned skip = m.idriveOnly() ? 1 : 0;
        const unsigned n = m.engineValues(keys, 1 + Plan::tiles - skip);
        if (m.engineWait()) at(ids, Plan::dial) = Plan::sign_engine_off;
        else if (!skip && !n) at(ids, Plan::dial) = Plan::sign_blank;   // every value switched off
        for (unsigned i = 0; i < n; ++i) {
            if (i + skip) tile(m, ids, i + skip - 1, keys[i]);
            else dial(m, ids, keys[i]);
        }
        at(ids, Plan::status) = Plan::faultsum + faultSum(m);
    }

    // the soot on the dial and in the filter's drawing, the other values below it
    static void dpf(const Model& m, unsigned* ids) {
        dial(m, ids, kSoot);
        const Shown soot = m.get(kSoot), regen = m.get(kRegen);
        const Style s = style(kSoot, true);
        const bool burning = regen.ok && regen.tenths;
        at(ids, Plan::shell) = Plan::shell_image + (burning ? 1 : 0);
        at(ids, Plan::core) = Plan::core_image + (soot.ok ? gaugeColour(soot, s) : 0) * Plan::core_step +
                              gaugeLevel(soot, s, Plan::core_levels);
        tile(m, ids, 6, kDpfDp);
        tile(m, ids, 7, kDpfKm);
        tile(m, ids, 8, kExhaust);
        if (regen.ok) at(ids, Plan::status) = Plan::regen + (burning ? 1 : 0);
    }

    // the Engine screen's fault line. "No fault codes" only when every unit the car has gave a whole, empty list
    static unsigned faultSum(const Model& m) {
        if (!m.carKnown() || !m.lastScan()) return 0;   // "not read"
        const UnitFaults& e = m.unitFaults(0);
        const UnitFaults& g = m.unitFaults(1);
        if (e.more || g.more) return 66;
        const unsigned n = m.totalCodes();
        if (n) return n > 64 ? 66 : 1 + n;
        if (m.allRead()) return 1;                 // no fault codes
        const bool gone = e.state != UnitFaults::kRead || (!m.noGearbox() && g.state != UnitFaults::kRead);
        return gone ? 68 : 67;                    // not all units read / list incomplete
    }

    // the fault screen's dial: a sign for the whole scan, with the number of codes
    static void sign(const Model& m, unsigned* ids) {
        const unsigned sum = m.scanned() ? faultSum(m) : 0;
        at(ids, Plan::dial) = !sum ? Plan::sign_scanning : sum == 1 ? Plan::sign_clean : sum == 2 ? Plan::sign_one :
                              sum < 66 ? Plan::sign_some : sum == 66 ? Plan::sign_many : Plan::sign_partial;
        if (sum < 2 || sum > 66) return;
        char text[12];
        snprintf(text, sizeof text, "%u", sum == 66 ? 64 : sum - 1);
        centred(ids, text);
    }

    static void faults(const Model& m, unsigned* ids) {
        const bool reading = !m.scanned();
        sign(m, ids);
        at(ids, Plan::hint) = Plan::hint_image;
        for (unsigned u = 0; u < 2; ++u) {
            const UnitFaults& f = m.unitFaults(u);
            unsigned state;
            if (reading) state = 3;
            else if (f.state == UnitFaults::kSilent) state = 1;
            else if (f.state == UnitFaults::kRefused) state = 2;
            else if (f.state == UnitFaults::kUnreachable) state = 4;
            else if (f.state == UnitFaults::kNotRead) state = 0;
            else if (f.more) state = 75;
            else if (f.incomplete) state = f.count ? 6 : 5;   // the codes that came are still listed
            else state = 10 + (f.count > 64 ? 64 : f.count);
            at(ids, Plan::fault_units + u) = Plan::unit + u;
            at(ids, Plan::fault_headers + u) = Plan::header + state;
            at(ids, Plan::rules + u) = Plan::rule;
            if (reading || f.state != UnitFaults::kRead) continue;
            for (unsigned c = 0; c < unsigned(Plan::codes); ++c) {
                const unsigned i = m.page() * Plan::codes + c;
                if (i >= f.count) break;
                const unsigned tile = Plan::tiles_first + 4 * (u * 6 + c);   // the first or the last row
                const Code& code = f.codes[i];
                at(ids, tile + 1) = Plan::code + codeState(code.status);
                at(ids, Plan::fault_first + u * Plan::codes + c) = Plan::hexpair + ((code.code >> 16) & 0xFF);
                at(ids, tile + 2) = Plan::hexpair + ((code.code >> 8) & 0xFF);
                at(ids, tile + 3) = Plan::hexpair + (code.code & 0xFF);
            }
        }
    }
};

}

#endif
