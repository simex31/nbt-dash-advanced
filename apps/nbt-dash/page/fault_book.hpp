// SPDX-License-Identifier: GPL-3.0-only
// The fault list in iDrive's own text screens: what each row and the detail screen say, from the reader's fault
// record (core/records.hpp) with the descriptions the reader added from dtc-texts.txt. No iDrive here, and no heap:
// fixed arrays and C strings only, as everywhere in the page.
//
// What the list shows, after myNBT 1.3's Fault memory and more:
//   - every unit the scan asked in one list: the engine, its second unit on a twin V8, and the gearbox (myNBT 1.3
//     lists the engine and the head unit)
//   - a heading row per unit that says plainly how its read went: the number of codes, "no fault codes" only for a
//     whole reply, an incomplete reply with the codes that came, no answer, refused or not passed on by the head unit
//     with the reason's name
//   - each code with its description and its state in words (active now, stored, pending, warning lamp), active first
//   - a detail screen per code with all eight ISO 14229 status bits in words and how long ago the scan was made
//   - read only: nothing here can clear a fault
#ifndef APPS_NBT_DASH_PAGE_FAULT_BOOK_HPP
#define APPS_NBT_DASH_PAGE_FAULT_BOOK_HPP

#include "apps/nbt-dash/page/model.hpp"
#include "core/tunnel.hpp"
#include <stdint.h>

namespace dash_page {

enum { kTextMax = 96, kBookUnits = 4, kBookRows = 1 + kBookUnits * (1 + kMaxCodes), kRowText = 200,
       kDetailText = 700 };

struct BookCode {
    unsigned code, status;
    char text[kTextMax + 1];
};

struct BookUnit {
    unsigned unit, state, nrc, flags, count;   // state: UnitFaults::State
    BookCode codes[kMaxCodes];
};

inline const char* unitName(unsigned unit) {
    switch (unit) {
    case 0x12: return "Engine";
    case 0x13: return "Engine, second unit";
    case 0x18: return "Gearbox";
    default: return "Control unit";
    }
}

// the state of a code in words, as the list shows it
inline void stateWords(unsigned status, char* out, unsigned size) {
    static const char* const names[] = {"Active now", "Stored", "Pending"};
    snprintf(out, size, "%s%s", names[codeState(status)], status & 0x80 ? ", warning lamp" : "");
}

class FaultBook {
public:
    FaultBook() { clear(); }

    void clear() {
        scan_ = 0;
        scan_ms_ = 0;
        units_ = 0;
        rows_ = 0;
    }

    bool empty() const { return !scan_; }
    unsigned rows() const { return rows_; }
    unsigned units() const { return units_; }
    const BookUnit& unit(unsigned i) const { return book_[i < kBookUnits ? i : 0]; }

    // F1 <scan> <ms> <units> / U <unit> <state> <nrc> <flags> <count> / D <code> <status> [<description>]
    bool parse(const char* record) {
        clear();
        const char* p = record;
        char line[64 + kTextMax];
        long long scan = 0, ms = 0, count = 0;
        bool head = false;
        int current = -1;
        while (nextLine(p, line, sizeof line)) {
            const char* q = line;
            char tag[4], name[16];
            long long unit, nrc, flags, code, status;
            if (!word(q, tag, sizeof tag)) { clear(); return false; }
            if (!strcmp(tag, "F1")) {
                if (head || !number(q, scan) || !number(q, ms) || !number(q, count)) { clear(); return false; }
                head = true;
            } else if (!strcmp(tag, "U")) {
                if (!head || !number(q, unit, 16) || !word(q, name, sizeof name) || !number(q, nrc, 16) ||
                    !number(q, flags) || !number(q, count)) { clear(); return false; }
                if (units_ >= unsigned(kBookUnits)) { current = -1; continue; }
                current = int(units_++);
                BookUnit& u = book_[current];
                u.unit = unsigned(unit) & 0xFF;
                u.state = unitState(name);
                u.nrc = unsigned(nrc) & 0xFF;
                u.flags = unsigned(flags) & 7;
                u.count = 0;
            } else if (!strcmp(tag, "D")) {
                if (!head || !number(q, code, 16) || !number(q, status, 16)) { clear(); return false; }
                if (current < 0) continue;
                BookUnit& u = book_[current];
                if (u.count >= unsigned(kMaxCodes)) continue;
                BookCode& c = u.codes[u.count++];
                c.code = unsigned(code) & 0xFFFFFF;
                c.status = unsigned(status) & 0xFF;
                while (*q == ' ') ++q;
                snprintf(c.text, sizeof c.text, "%s", q);
            } else { clear(); return false; }
        }
        if (!head) { clear(); return false; }
        scan_ = unsigned(scan);
        scan_ms_ = ms > 0 ? uint64_t(ms) : 0;
        for (unsigned u = 0; u < units_; ++u) sortCodes(book_[u].codes, book_[u].count);
        index();
        return true;
    }

    // the row of the list: -1 for the heading row of unit `u`, otherwise the code's index in its unit
    bool row(unsigned r, unsigned& u, int& code) const {
        if (r >= rows_) return false;
        u = row_unit_[r];
        code = row_code_[r];
        return true;
    }

    // the line above the list
    void heading(uint64_t now_ms, char* out, unsigned size) const {
        if (empty()) {
            snprintf(out, size, "No fault scan yet. It starts when the fault screen of the dashboard opens.");
            return;
        }
        char age[32];
        ago(now_ms, age, sizeof age);
        unsigned total = 0;
        for (unsigned u = 0; u < units_; ++u) total += book_[u].count;
        if (!total) snprintf(out, size, "Read %s. No fault codes listed.", age);
        else snprintf(out, size, "Read %s. %u fault code%s.", age, total, total == 1 ? "" : "s");
    }

    // one row of the list
    void rowText(unsigned r, char* out, unsigned size) const {
        unsigned u = 0;
        int code = -1;
        if (!row(r, u, code)) { if (size) out[0] = 0; return; }
        const BookUnit& b = book_[u];
        if (code < 0) { unitLine(b, out, size); return; }
        const BookCode& c = b.codes[code];
        char state[48];
        stateWords(c.status, state, sizeof state);
        snprintf(out, size, "%06X  %s. %s", c.code, c.text[0] ? c.text : "No description in the table", state);
    }

    // the detail screen of a row: one Richtext cell, whose line breaks iDrive keeps
    void detail(unsigned r, uint64_t now_ms, char* out, unsigned size) const {
        unsigned u = 0;
        int code = -1;
        if (!row(r, u, code)) { snprintf(out, size, "This fault is no longer in the list."); return; }
        const BookUnit& b = book_[u];
        char age[32];
        ago(now_ms, age, sizeof age);
        if (code < 0) {
            char line[kRowText];
            unitLine(b, line, sizeof line);
            snprintf(out, size, "%s\nRead %s.\n%s", line, age, explain(b));
            return;
        }
        const BookCode& c = b.codes[code];
        static const char* const bits[8] = {
            "Failing at this moment", "Failed in this driving cycle", "Pending (not confirmed yet)",
            "Confirmed (stored in the fault memory)", "Test not completed since the memory was last cleared",
            "Failed since the memory was last cleared", "Test not completed in this driving cycle",
            "Warning lamp requested"
        };
        char state[48];
        stateWords(c.status, state, sizeof state);
        int used = snprintf(out, size, "%06X  %s\n%s\n%s. Read %s.\n", c.code, unitName(b.unit),
                            c.text[0] ? c.text : "No description in the table for this code.", state, age);
        for (unsigned i = 0; i < 8 && used > 0 && unsigned(used) < size; ++i)
            used += snprintf(out + used, size - used, "\n%s: %s", bits[i], c.status & (1u << i) ? "yes" : "no");
        if (used > 0 && unsigned(used) < size) snprintf(out + used, size - used, "\nStatus byte %02X", c.status);
    }

private:
    unsigned scan_;
    uint64_t scan_ms_;
    unsigned units_, rows_;
    BookUnit book_[kBookUnits];
    unsigned char row_unit_[kBookRows];
    short row_code_[kBookRows];

    void ago(uint64_t now_ms, char* out, unsigned size) const {
        if (!scan_ms_ || !now_ms || now_ms < scan_ms_) { snprintf(out, size, "just now"); return; }
        const uint64_t s = (now_ms - scan_ms_) / 1000;
        if (s < 60) snprintf(out, size, "just now");
        else if (s < 3600) snprintf(out, size, "%u min ago", unsigned(s / 60));
        else snprintf(out, size, "%u h ago", unsigned(s / 3600));
    }

    static void unitLine(const BookUnit& b, char* out, unsigned size) {
        const char* name = unitName(b.unit);
        switch (b.state) {
        case UnitFaults::kRead:
            if (b.flags & 1) snprintf(out, size, "%s: more than %u fault codes, the first %u listed", name, b.count, b.count);
            else if (b.flags & 6)
                snprintf(out, size, "%s: reply incomplete, %u code%s listed", name, b.count, b.count == 1 ? "" : "s");
            else if (!b.count) snprintf(out, size, "%s: no fault codes", name);
            else snprintf(out, size, "%s: %u fault code%s", name, b.count, b.count == 1 ? "" : "s");
            break;
        case UnitFaults::kSilent: snprintf(out, size, "%s: no answer", name); break;
        case UnitFaults::kRefused:
            snprintf(out, size, "%s: refused the request (%02X %s)", name, b.nrc, dash::nrcName(b.nrc));
            break;
        case UnitFaults::kUnreachable:
            snprintf(out, size, "%s: not passed on by the head unit (%02X %s)", name, b.nrc, dash::nrcName(b.nrc));
            break;
        default: snprintf(out, size, "%s: not read", name);
        }
    }

    static const char* explain(const BookUnit& b) {
        switch (b.state) {
        case UnitFaults::kRead:
            if (b.flags & 6) return "The reply was cut or did not cover the asked statuses, so there may be more codes.";
            if (b.flags & 1) return "The unit has more codes than the reader keeps.";
            return b.count ? "Pending and stored codes, as a workshop tester lists them." :
                             "The whole reply came and holds no pending or stored codes.";
        case UnitFaults::kSilent: return "The unit did not answer. A car with a manual gearbox has no gearbox unit.";
        case UnitFaults::kRefused: return "The unit answered but would not report its fault memory.";
        case UnitFaults::kUnreachable: return "The head unit would not pass the request to this unit.";
        default: return "This unit has not been read yet.";
        }
    }

    void index() {
        rows_ = 0;
        for (unsigned u = 0; u < units_; ++u) {
            row_unit_[rows_] = (unsigned char)u;
            row_code_[rows_++] = -1;
            for (unsigned i = 0; i < book_[u].count; ++i) {
                row_unit_[rows_] = (unsigned char)u;
                row_code_[rows_++] = short(i);
            }
        }
    }
};

}

#endif
