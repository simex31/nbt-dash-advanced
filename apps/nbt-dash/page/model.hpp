// SPDX-License-Identifier: GPL-3.0-only
// What the page knows: CDS values, the reader's records (car, values, faults) and the screen the driver chose. No
// iDrive and no QNX here, and nothing that allocates: the page runs inside iDrive's own process, so it uses fixed
// arrays, C strings and the stack only (the platform's rules), and every text it parses has a size limit.
//
// Units on the page: tenths of the unit the tile shows (°C, bar, MPa, %, km, Nm, g, hPa).
#ifndef APPS_NBT_DASH_PAGE_MODEL_HPP
#define APPS_NBT_DASH_PAGE_MODEL_HPP

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace dash_page {

// the Engine screen's values in the page's order (panel/layout.py KEYS), then the DPF screen's
enum Key {
    kCoolant, kEngineOil, kGearOil, kBoost, kIntake, kOilPress, kTorque, kRail, kBattery, kOutside, kRange, kCabin,
    kTileKeys,
    kSoot = kTileKeys, kDpfDp, kDpfKm, kExhaust, kRegen, kKeyCount
};

// kRecordMax: a fault record with descriptions, four units of 64 codes (about 28 KB), stays under it
// (core/dtctext.hpp; tests/test_core.cpp checks the worst case)
enum { kMaxProfileValues = 32, kKeyLen = 24, kMaxCodes = 64, kRecordMax = 32768 };

// a reader value older than this is shown as "--" (myNBT's Particulate filter: ten seconds), or three of its periods
// for a value read less often. The reader and the page share the monotonic clock, so a record's times compare with now
enum { kStaleMs = 10000 };

struct Shown {
    bool ok, guess;
    int tenths;
    Shown() : ok(false), guess(false), tenths(0) {}
    Shown(int t, bool g) : ok(true), guess(g), tenths(t) {}
};

struct Code {
    unsigned code, status;
};

struct UnitFaults {
    enum State { kNotRead, kRead, kRefused, kSilent, kUnreachable };   // kUnreachable: the head unit refused it
    State state;
    unsigned unit, count;
    bool more;           // the unit has more than the reader keeps (64)
    bool incomplete;     // the reply was cut, or does not cover the asked statuses: an empty list proves nothing
    Code codes[kMaxCodes];
    UnitFaults() : state(kNotRead), unit(0), count(0), more(false), incomplete(false) {}
    // myNBT 1.3.0's rule: only a whole reply with zero codes is "no fault codes"
    bool clean() const { return state == kRead && !incomplete && !more && count == 0; }
};

// a V8's second engine unit (0x13) shares the engine's place on the screens: its codes come after the first unit's. One
// of the two not read makes the list incomplete, so it never counts as "no fault codes". FaultBook lists them apart
inline void joinFaults(UnitFaults& engine, const UnitFaults& second) {
    if (!second.unit || (engine.state != UnitFaults::kRead && second.state != UnitFaults::kRead)) return;
    if (engine.state != UnitFaults::kRead || second.state != UnitFaults::kRead) {
        if (second.state == UnitFaults::kRead) engine = second;
        engine.incomplete = true;
        return;
    }
    engine.more = engine.more || second.more;
    engine.incomplete = engine.incomplete || second.incomplete;
    for (unsigned i = 0; i < second.count; ++i) {
        if (engine.count >= unsigned(kMaxCodes)) { engine.more = true; break; }
        engine.codes[engine.count++] = second.codes[i];
    }
}

// "active" when the code's test fails now (bit 0), "pending" when it failed this cycle but is not confirmed (bit 2
// without bit 3), "stored" otherwise
inline unsigned codeState(unsigned status) {
    if (status & 0x01) return 0;
    if ((status & 0x04) && !(status & 0x08)) return 2;
    return 1;
}

// a unit's state from the reader's word for it (core/records.hpp)
inline UnitFaults::State unitState(const char* name) {
    return !strcmp(name, "read") ? UnitFaults::kRead : !strcmp(name, "refused") ? UnitFaults::kRefused :
           !strcmp(name, "silent") ? UnitFaults::kSilent :
           !strcmp(name, "unreachable") ? UnitFaults::kUnreachable : UnitFaults::kNotRead;
}

// active codes first, then stored, then pending, each in the order the unit sent them (at most kMaxCodes)
template<class Item> void sortCodes(Item* codes, unsigned count) {
    for (unsigned i = 1; i < count; ++i) {
        const Item c = codes[i];
        unsigned j = i;
        while (j > 0 && codeState(codes[j - 1].status) > codeState(c.status)) { codes[j] = codes[j - 1]; --j; }
        codes[j] = c;
    }
}

// the next space-separated word of a line, at most size - 1 characters
inline bool word(const char*& p, char* out, unsigned size) {
    while (*p == ' ' || *p == '\t') ++p;
    unsigned n = 0;
    while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r') {
        if (n + 1 >= size) return false;
        out[n++] = *p++;
    }
    out[n] = 0;
    return n > 0;
}

inline bool number(const char*& p, long long& out, int base = 10) {
    while (*p == ' ') ++p;
    char* end = 0;
    out = strtoll(p, &end, base);
    if (end == p) return false;
    p = end;
    return true;
}

// the next line of a record; false at the end
inline bool nextLine(const char*& p, char* line, unsigned size) {
    if (!*p) return false;
    unsigned n = 0;
    while (*p && *p != '\n') {
        if (n + 1 < size) line[n++] = *p;
        ++p;
    }
    if (*p == '\n') ++p;
    line[n] = 0;
    return true;
}

class Model {
public:
    enum Screen { kEngine, kFaults, kDpf };   // in the order of the toolbar buttons

    // OPTION > Settings > Screens (options.hpp): a bit per Engine value (1 << key) and one for the DPF button; a set
    // bit hides it, and the reader is no longer asked for what only it showed
    enum { kDpfButton = 1u << kTileKeys, kChoices = kTileKeys + 1, kChoiceMask = (1u << kChoices) - 1 };

    Model() : now_ms_(0), hidden_(0), burning_(false), spent_(false), last_km_(-1) { engine_wait_ = loading_ = given_up_ = false; reset(); }

    void hide(unsigned mask) { hidden_ = mask & kChoiceMask; }
    unsigned hidden() const { return hidden_; }
    bool shown(Key key) const { return key >= kTileKeys || !(hidden_ & (1u << key)); }

    void reset() {
        for (unsigned i = 0; i < kKeyCount; ++i) cds_[i] = Shown();
        forgetCar();
        screen_ = kEngine;
        page_ = 0;
        scan_ = 0;
    }

    void newVisit() {
        const unsigned scan = scan_;
        reset();
        scan_ = scan;
    }

    void forgetCar() {
        car_known_ = false;
        engine_file_[0] = gearbox_file_[0] = 0;
        no_gearbox_ = false;
        value_count_ = 0;
        burning_ = spent_ = false;
        last_km_ = -1;
        for (unsigned i = 0; i < kMaxProfileValues; ++i) {
            raw_[i] = Shown(); keys_[i][0] = 0; guess_[i] = false; raw_ms_[i] = 0; period_ms_[i] = 0;
        }
        for (unsigned u = 0; u < 2; ++u) faults_[u] = UnitFaults();
        scan_done_ = 0;
        faults_ms_ = 0;
        faults_known_ = false;
    }

    // ---------------------------------------------------------------- inputs

    void cds(Key key, int tenths) { if (key < kKeyCount) cds_[key] = Shown(tenths, false); }
    // the page's monotonic clock, for the age of reader values; 0 shows every value however old (the PC previews)
    void clock(uint64_t now_ms) { now_ms_ = now_ms; }
    // the ignition guard (dash.hpp): the engine has not run lately, so the reader is not asked for anything and the
    // page shows "Start the engine to read the car" with iDrive's own values only
    void waitEngine(bool waiting) { engine_wait_ = waiting; }
    bool engineWait() const { return engine_wait_; }
    // no reading of this visit yet (dash.hpp): "Reading the car..." with iDrive's own values only. given_up: none will
    // come, so a car that is not known is not waited for either
    void load(bool loading, bool given_up = false) { loading_ = loading; given_up_ = given_up; }
    bool loading() const { return loading_ || (!car_known_ && !given_up_); }
    // a value the reader read at or after this time
    bool readSince(uint64_t ms) const {
        for (unsigned i = 0; i < value_count_; ++i) if (raw_[i].ok && raw_ms_[i] >= ms) return true;
        return false;
    }

    // the car record: which value files the reader uses. The page reads the same files from home to learn which
    // value is which (their order) and how sure each identifier is (trust "guess" draws a question mark)
    bool car(const char* record, const char* home) {
        char engine[64] = "", gearbox[64] = "";
        bool no_gearbox = false;
        const char* p = record;
        char line[200];
        while (nextLine(p, line, sizeof line)) {
            const char* q = line;
            char tag[8], unit[8], state[16], index[16], sgbd[32], file[64];
            if (!word(q, tag, sizeof tag) || strcmp(tag, "I1") || !word(q, unit, sizeof unit) ||
                !word(q, state, sizeof state) || !word(q, index, sizeof index) || !word(q, sgbd, sizeof sgbd) ||
                !word(q, file, sizeof file) || !plainName(file)) return false;
            if (!strcmp(unit, "12")) snprintf(engine, sizeof engine, "%s", file);
            else if (!strcmp(unit, "18")) { snprintf(gearbox, sizeof gearbox, "%s", file); no_gearbox = !strcmp(state, "silent"); }
        }
        if (!engine[0] || !gearbox[0]) return false;
        if (car_known_ && !strcmp(engine, engine_file_) && !strcmp(gearbox, gearbox_file_)) {
            no_gearbox_ = no_gearbox;
            return true;
        }
        forgetCar();
        no_gearbox_ = no_gearbox;
        if (!profile(home, engine) || !profile(home, gearbox)) { forgetCar(); return false; }
        snprintf(engine_file_, sizeof engine_file_, "%s", engine);
        snprintf(gearbox_file_, sizeof gearbox_file_, "%s", gearbox);
        car_known_ = true;
        return true;
    }

    // V1 <newest> { <age or -1> <tenths> } x values. A value the reader has not read yet keeps the one shown, with the
    // time it was read, so it turns to "--" once it is too old
    bool values(const char* record) {
        if (!car_known_) return false;
        const char* p = record;
        char tag[4];
        long long newest, age, tenths;
        if (!word(p, tag, sizeof tag) || strcmp(tag, "V1") || !number(p, newest)) return false;
        Shown fresh[kMaxProfileValues];
        uint64_t when[kMaxProfileValues];
        for (unsigned i = 0; i < value_count_; ++i) {
            if (!number(p, age) || !number(p, tenths) ||
                tenths < -2147483647 || tenths > 2147483647) return false;   // regen_mode is a whole word
            fresh[i] = age >= 0 ? Shown(int(tenths), guess_[i]) : raw_[i];
            when[i] = age >= 0 ? (newest > age ? uint64_t(newest - age) : 1) : raw_ms_[i];
        }
        while (*p == ' ') ++p;
        if (*p != '\n' || p[1]) return false;
        for (unsigned i = 0; i < value_count_; ++i) { raw_[i] = fresh[i]; raw_ms_[i] = when[i]; }
        followRegeneration();
        return true;
    }

    // whether the fault record that begins with this line is the one shown already
    bool hasFaults(const char* first_line) const {
        char tag[4];
        long long scan = 0, ms = 0;
        const char* q = first_line;
        return faults_known_ && word(q, tag, sizeof tag) && !strcmp(tag, "F1") && number(q, scan) && number(q, ms) &&
               unsigned(scan) == scan_done_ && ms == faults_ms_;
    }

    // F1 <scan> <ms> <units> / U <unit> <state> <nrc> <flags> <count> / D <code> <status>
    bool faults(const char* record) {
        if (!car_known_) return false;
        UnitFaults units[3];   // the engine, the gearbox, a V8's second engine unit
        const char* p = record;
        char line[96];
        long long scan = 0, ms = 0, count = 0;
        int current = -1;
        bool head = false;
        while (nextLine(p, line, sizeof line)) {
            const char* q = line;
            char tag[4], name[12];
            long long unit, nrc, flags, code, status;
            if (!word(q, tag, sizeof tag)) return false;
            if (!strcmp(tag, "F1")) {
                if (head || !number(q, scan) || !number(q, ms) || !number(q, count)) return false;
                // the page looks three times a second and a scan stays for minutes: the one it has is not read again
                if (faults_known_ && unsigned(scan) == scan_done_ && ms == faults_ms_) return true;
                head = true;
            } else if (!strcmp(tag, "U")) {
                if (!head || !number(q, unit, 16) || !word(q, name, sizeof name) || !number(q, nrc, 16) ||
                    !number(q, flags) || !number(q, count)) return false;
                const int slot = unit == 0x12 ? 0 : unit == 0x18 ? 1 : unit == 0x13 ? 2 : -1;
                current = slot;
                if (slot < 0) continue;
                UnitFaults& u = units[slot];
                u.unit = unsigned(unit);
                u.state = unitState(name);
                u.more = (flags & 1) != 0;
                u.incomplete = (flags & 6) != 0;
            } else if (!strcmp(tag, "D")) {
                if (!head || !number(q, code, 16) || !number(q, status, 16)) return false;
                if (current < 0) continue;
                UnitFaults& u = units[current];
                if (u.count < unsigned(kMaxCodes)) {
                    u.codes[u.count].code = unsigned(code) & 0xFFFFFF;
                    u.codes[u.count].status = unsigned(status) & 0xFF;
                    ++u.count;
                }
            } else return false;
        }
        if (!head) return false;
        joinFaults(units[0], units[2]);
        for (unsigned u = 0; u < 2; ++u) { faults_[u] = units[u]; sortCodes(faults_[u].codes, faults_[u].count); }
        scan_done_ = unsigned(scan);
        faults_ms_ = ms;
        faults_known_ = true;
        if (page_ >= pages()) page_ = 0;
        return true;
    }

    // a toolbar button: its screen. Opening the fault screen asks the reader for a new scan; its button pressed again
    // turns to the next page of codes, after the last one to the first
    void press(Screen screen) {
        if (screen == kDpf && !dpfScreen()) return;
        if (screen == kFaults && screen_ == kFaults) { page_ = page_ + 1 < pages() ? page_ + 1 : 0; return; }
        if (screen == kFaults) ++scan_;
        screen_ = screen;
        page_ = 0;
    }

    // ---------------------------------------------------------------- what the screens show

    Screen screen() const { return screen_; }
    unsigned page() const { return page_; }
    unsigned pages() const {
        unsigned most = 1;
        for (unsigned u = 0; u < 2; ++u) {
            const unsigned n = (faults_[u].count + 2) / 3;
            if (n > most) most = n;
        }
        return most > 22 ? 22 : most;
    }
    unsigned scanWanted() const { return scan_; }
    unsigned lastScan() const { return car_known_ ? scan_done_ : 0; }
    bool scanned() const { return car_known_ && scan_done_ == scan_ && scan_ != 0; }
    bool carKnown() const { return car_known_; }
    const UnitFaults& unitFaults(unsigned i) const { return faults_[i < 2 ? i : 0]; }

    // a diesel: its value files name the DPF soot or the OBD DPF values
    bool diesel() const {
        return index("soot") >= 0 || index("dpf_dp_obd") >= 0 || index("dpf_in_obd") >= 0 || index("dpf_km") >= 0;
    }

    Shown get(Key key) const {
        switch (key) {
        case kCoolant: case kOutside: case kCabin: case kRange: return cds_[key];
        // some cars send 255 (not known) for the battery's charge: then the engine unit's own figure
        case kBattery: return cds_[key].ok ? cds_[key] : raw("battery_soc");
        // the engine's own sensor where its tables have one: iDrive's value follows the cluster's gauge, 10 to 30 C off
        // on diesels (myNBT 1.3.3). Exactly zero degrees is a sensor that says nothing
        case kEngineOil: { const Shown s = raw("oil_dde"); return s.ok && s.tenths ? s : cds_[key]; }
        case kGearOil: { const Shown s = raw("gear_oil"); return s.ok ? s : raw("gear_oil_dde"); }
        case kBoost: {   // the charge pressure above the outside air, both in tenths of hPa: tenths of bar
            // a DID first, the OBD PID where the DME refused the DID (MEVD17.2.4)
            Shown abs = raw("boost_abs"), amb = raw("ambient");
            if (!abs.ok) abs = raw("boost_abs_obd");
            if (!amb.ok) amb = raw("ambient_obd");
            if (!abs.ok || !amb.ok) return Shown();
            return Shown(rounded(abs.tenths - amb.tenths, 1000), abs.guess || amb.guess);
        }
        case kRail: { const Shown s = raw("rail"); return s.ok ? Shown(rounded(s.tenths, 10), s.guess) : s; }   // bar: MPa
        case kIntake: return raw("intake");
        case kOilPress: return raw("oil_press");
        case kTorque: return raw("torque");
        case kSoot: return raw("soot");
        case kDpfDp: { const Shown s = raw("dpf_dp"); return s.ok ? s : raw("dpf_dp_obd"); }
        case kDpfKm: return raw("dpf_km");
        case kExhaust: { const Shown s = raw("egt"); return s.ok ? s : raw("dpf_in_obd"); }
        case kRegen: {
            if (raw("regen_mode").ok) return Shown(burning_ ? 1 : 0, false);
            const Shown s = raw("regen_obd"); return s.ok ? Shown((s.tenths / 10) & 1, false) : s;
        }
        default: return Shown();
        }
    }

    // the DPF screen and its button: on a diesel, unless switched off in the settings
    bool dpfScreen() const { return diesel() && !(hidden_ & kDpfButton); }

    // only iDrive's own values are on show: no reading of this visit yet, or the ignition guard
    bool idriveOnly() const { return loading() || engine_wait_; }

    // the Engine screen's values in order: one switched off in the settings, or one this car does not have, makes room
    // for the next
    unsigned engineValues(Key* out, unsigned room) const {
        unsigned n = 0;
        for (unsigned k = 0; k < unsigned(kTileKeys) && n < room; ++k) {
            const Key key = Key(k);
            if (!shown(key) || !available(key) || (idriveOnly() && !fromIdrive(key))) continue;
            out[n++] = key;
        }
        return n;
    }

    static bool fromIdrive(Key key) {
        return key == kCoolant || key == kEngineOil || key == kBattery || key == kOutside || key == kCabin || key == kRange;
    }

    // CDS values always count (iDrive has them on every car); reader values only when the car's files name them
    bool available(Key key) const {
        if (fromIdrive(key)) return true;
        switch (key) {
        case kGearOil: return index("gear_oil") >= 0 || index("gear_oil_dde") >= 0;
        case kBoost: return (index("boost_abs") >= 0 || index("boost_abs_obd") >= 0) &&
                            (index("ambient") >= 0 || index("ambient_obd") >= 0);
        case kRail: return index("rail") >= 0;
        case kIntake: return index("intake") >= 0;
        case kOilPress: return index("oil_press") >= 0;
        case kTorque: return index("torque") >= 0;
        default: return false;
        }
    }

    // the reader's value mask (core/reader.hpp: bit i asks for profile value i): the ticked Engine
    // values and, with the DPF button on, the DPF's. Both screens ask for both: a regeneration is followed from either,
    // and changing screens shows no dashes. A value of the car's files that no screen uses is still read, as before
    unsigned readMask() const {
        unsigned mask = 0;
        for (unsigned i = 0; i < value_count_ && i < 32; ++i) {
            const int use = consumer(keys_[i]);
            const bool needed = use < 0 ? true :
                                use == int(kSoot) ? dpfScreen() : shown(Key(use));
            if (needed && !spare(keys_[i])) mask |= 1u << i;
        }
        return mask;
    }

    unsigned totalCodes() const { return faults_[0].count + faults_[1].count; }
    // the gearbox did not answer who it is (a manual gearbox has no unit): its fault list is not missed
    bool noGearbox() const { return no_gearbox_; }
    // every unit the car has gave a whole fault list (it may hold codes)
    bool allRead() const {
        for (unsigned u = 0; u < 2; ++u) {
            const UnitFaults& f = faults_[u];
            if (u == 1 && no_gearbox_ && f.state != UnitFaults::kRead) continue;
            if (f.state != UnitFaults::kRead || f.incomplete || f.more) return false;
        }
        return true;
    }

private:
    Shown cds_[kKeyCount];
    bool car_known_, no_gearbox_;
    bool engine_wait_, loading_, given_up_;
    char engine_file_[64], gearbox_file_[64];
    unsigned value_count_;
    char keys_[kMaxProfileValues][kKeyLen];
    bool guess_[kMaxProfileValues];
    Shown raw_[kMaxProfileValues];
    uint64_t raw_ms_[kMaxProfileValues];   // when the reader read it (monotonic ms), 0: never
    unsigned period_ms_[kMaxProfileValues];
    uint64_t now_ms_;
    UnitFaults faults_[2];
    unsigned scan_done_;
    long long faults_ms_;   // when the scan shown was made, and whether there is one
    bool faults_known_;
    Screen screen_;
    unsigned page_, scan_;
    unsigned hidden_;
    bool burning_;   // a regeneration runs, by the engine's own word
    bool spent_;     // it succeeded, but the word is still up
    int last_km_;    // since the last regeneration, tenths; -1: not read yet

    // the operating mode's bit 1 starts a regeneration. Some units take the word back while the filter still burns, so
    // hot exhaust carries it on; heat alone never starts one, full load heats it as much. The distance since the last
    // one starting again is its end, however hot the exhaust stays (myNBT 1.3.3's rules)
    void followRegeneration() {
        const Shown mode = raw("regen_mode"), exhaust = get(kExhaust), km = raw("dpf_km");
        const bool word = mode.ok && (unsigned(mode.tenths) & 2);
        const bool done = km.ok && last_km_ >= 0 && km.tenths + 5 < last_km_;   // half a kilometre less
        if (km.ok) last_km_ = km.tenths;
        if (!word) spent_ = false;
        if (done) { burning_ = false; spent_ = word; }
        else if (word) burning_ = !spent_;
        else if (!mode.ok || !exhaust.ok || exhaust.tenths < 4500) burning_ = false;
    }

    // which shown value a profile value feeds (get() above): an Engine value, kSoot for the DPF screen, -1 for none
    static int consumer(const char* key) {
        static const char* const tiles[] = {"gear_oil", "gear_oil_dde", "boost_abs", "boost_abs_obd", "ambient",
                                            "ambient_obd", "rail", "intake", "oil_press", "torque", "oil_dde",
                                            "battery_soc"};
        static const Key uses[] = {kGearOil, kGearOil, kBoost, kBoost, kBoost, kBoost, kRail, kIntake, kOilPress, kTorque,
                                   kEngineOil, kBattery};
        for (unsigned i = 0; i < sizeof uses / sizeof uses[0]; ++i) if (!strcmp(key, tiles[i])) return int(uses[i]);
        static const char* const dpf[] = {"soot", "dpf_dp", "dpf_dp_obd", "dpf_km", "egt", "dpf_in_obd", "regen_obd",
                                          "regen_mode"};
        for (unsigned i = 0; i < sizeof dpf / sizeof dpf[0]; ++i) if (!strcmp(key, dpf[i])) return int(kSoot);
        return -1;
    }

    // a second source is not read while the first one answers: every read costs tunnel time
    bool spare(const char* key) const {
        if (!strcmp(key, "battery_soc")) return cds_[kBattery].ok;
        static const char* const pairs[][2] = {{"gear_oil_dde", "gear_oil"}, {"boost_abs_obd", "boost_abs"},
                                               {"ambient_obd", "ambient"}, {"dpf_dp_obd", "dpf_dp"},
                                               {"dpf_in_obd", "egt"}, {"regen_obd", "regen_mode"}};
        for (unsigned i = 0; i < sizeof pairs / sizeof pairs[0]; ++i)
            if (!strcmp(key, pairs[i][0])) return raw(pairs[i][1]).ok;
        return false;
    }

    static int rounded(int value, int divisor) {
        return value >= 0 ? (value + divisor / 2) / divisor : -((-value + divisor / 2) / divisor);
    }

    static bool plainName(const char* name) {
        if (!name[0] || name[0] == '.' || strlen(name) > 60) return false;
        for (const char* c = name; *c; ++c)
            if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '-' || *c == '.' || *c == '_')) return false;
        return true;
    }

    int index(const char* key) const {
        for (unsigned i = 0; i < value_count_; ++i) if (!strcmp(keys_[i], key)) return int(i);
        return -1;
    }

    Shown raw(const char* key) const {
        const int i = index(key);
        if (i < 0) return Shown();
        if (now_ms_ && raw_[i].ok) {
            const uint64_t limit = 3ull * period_ms_[i] > uint64_t(kStaleMs) ? 3ull * period_ms_[i] : uint64_t(kStaleMs);
            if (!raw_ms_[i] || (now_ms_ > raw_ms_[i] && now_ms_ - raw_ms_[i] > limit)) return Shown();
        }
        return raw_[i];
    }

    // only the value lines' keys and trust words, in the reader's order (core/profile.hpp)
    bool profile(const char* home, const char* file) {
        char path[160];
        if (snprintf(path, sizeof path, "%s/%s", home, file) >= int(sizeof path)) return false;
        FILE* f = fopen(path, "r");
        if (!f) return false;
        char line[200];
        bool ok = true;
        while (ok && fgets(line, sizeof line, f)) {
            const char* p = line;
            char tag[8], key[kKeyLen], field[24], last[24] = "";
            if (!word(p, tag, sizeof tag) || strcmp(tag, "value")) continue;
            if (!word(p, key, sizeof key) || value_count_ >= unsigned(kMaxProfileValues)) { ok = false; break; }
            unsigned fields = 0, period = 0;
            while (word(p, field, sizeof field)) {
                snprintf(last, sizeof last, "%s", field);
                if (++fields == 11) period = unsigned(strtoul(field, 0, 10));   // the 11th field after the key
            }
            snprintf(keys_[value_count_], kKeyLen, "%s", key);
            period_ms_[value_count_] = period;
            guess_[value_count_] = fields >= 12 && !strcmp(last, "guess");
            ++value_count_;
        }
        fclose(f);
        return ok;
    }
};

}

#endif
