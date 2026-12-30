// SPDX-License-Identifier: GPL-3.0-only
// The page's model and view on a PC: the records the reader writes, CDS values, the toolbar button, and the picture
// each model gets. With an output folder it also writes, per scene, the picture number of every model, which
// tools/page_preview.py draws into PNGs from the generated description and pictures.
//
// usage: test_page_model [scene folder]
#include "apps/nbt-dash/page/board.hpp"
#include <assert.h>

using namespace dash_page;

static unsigned checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static const char* scenes = 0;

static void scene(const char* name, const Model& m) {
    unsigned ids[Board::kCount];
    Board::draw(m, ids);
    for (unsigned i = 0; i < unsigned(Board::kCount); ++i) CHECK(ids[i] >= 61000 && ids[i] < 65000);
    if (!scenes) return;
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ids", scenes, name);
    FILE* f = fopen(path, "w");
    if (!f) return;
    for (unsigned i = 0; i < unsigned(Board::kCount); ++i) fprintf(f, "%u %u\n", Plan::first + i, ids[i]);
    fclose(f);
}

static unsigned id(const Model& m, unsigned model) {
    unsigned ids[Board::kCount];
    Board::draw(m, ids);
    return ids[model - Plan::first];
}

// a tile's picture: 0 its ring, 1 its caption, 2 and 3 its number
static unsigned tile(const Model& m, unsigned t, unsigned part) { return id(m, Plan::tiles_first + 4 * t + part); }

static void cdsValues(Model& m) {
    m.cds(kCoolant, 880);
    m.cds(kEngineOil, 1020);
    m.cds(kBattery, 800);
    m.cds(kOutside, 45);
    m.cds(kCabin, 212);
    m.cds(kRange, 6120);
}

static void testFormat() {
    char t[5];
    format4(Shown(142, false), 1, t); CHECK(!strcmp(t, "14.2"));
    format4(Shown(18, false), 1, t); CHECK(!strcmp(t, " 1.8"));
    format4(Shown(-5, false), 1, t); CHECK(!strcmp(t, "-0.5"));
    format4(Shown(9500, false), 0, t); CHECK(!strcmp(t, " 950"));
    format4(Shown(-405, false), 0, t); CHECK(!strcmp(t, " -41"));
    format4(Shown(1234, false), 1, t); CHECK(!strcmp(t, " 123"));   // 100 and more: no decimal
    format4(Shown(999999, false), 0, t); CHECK(!strcmp(t, "9999"));
    format4(Shown(-99999, false), 0, t); CHECK(!strcmp(t, "-999"));
    format4(Shown(), 0, t); CHECK(!strcmp(t, "  --"));
    CHECK(pairImage(Plan::pair, 0, ' ', ' ') == unsigned(Plan::pair));
    CHECK(pairImage(Plan::pair, 1, '-', '.') == unsigned(Plan::pair) + 169 + 11 * 13 + 12);
    // a gauge: empty at its low end, the first step at once above it, full from its high end on
    const Style c = style(kCoolant, true);
    CHECK(gaugeLevel(Shown(), c, 30) == 0 && gaugeLevel(Shown(300, false), c, 30) == 0 && gaugeLevel(Shown(401, false), c, 30) == 1);
    CHECK(gaugeLevel(Shown(880, false), c, 30) == 18 && gaugeLevel(Shown(9999, false), c, 30) == 30);
    CHECK(gaugeColour(Shown(1079, false), c) == 0 && gaugeColour(Shown(1080, false), c) == 1 && gaugeColour(Shown(1150, false), c) == 2);
    // amber and red pictures exist only from warn_percent of a gauge on (panel/layout.py): no limit is lower
    for (unsigned k = 0; k < unsigned(kKeyCount); ++k)
        for (unsigned d = 0; d < 2; ++d) {
            const Style s = style(Key(k), d != 0);
            if (s.amber == kNoLimit) continue;
            const unsigned levels[] = {Plan::levels, Plan::ring_levels, Plan::core_levels};
            for (unsigned i = 0; i < 3; ++i)
                CHECK(gaugeLevel(Shown(s.amber, false), s, levels[i]) >= levels[i] * Plan::warn_percent / 100);
        }
}

static const char* kN57Car = "I1 12 known 0F1EF0 D73N57E0 engine-dde7-n57.cfg\nI1 18 known 0F14B8 GKEB23TU gearbox-zf8hp.cfg\n";

static void testDiesel() {
    Model m;
    cdsValues(m);
    CHECK(!m.carKnown());
    scene("waiting", m);
    CHECK(id(m, Plan::dial) == unsigned(Plan::sign_wait));
    CHECK(id(m, Plan::tiles_first + 1) == unsigned(Plan::caption) + 2 * kCoolant);   // CDS tiles before the car is known
    // the reader was given up on before it knew the car: iDrive's own values, the first on the dial, and no waiting
    m.load(false, true);
    CHECK(id(m, Plan::dial) == unsigned(Plan::level) + 18 && tile(m, 0, 1) == unsigned(Plan::caption) + 2 * kEngineOil);
    CHECK(tile(m, 5, 1) == unsigned(Plan::caption_blank) && id(m, Plan::status) == unsigned(Plan::faultsum));
    m.press(Model::kDpf);
    CHECK(m.screen() == Model::kEngine);
    m.load(false);
    CHECK(id(m, Plan::dial) == unsigned(Plan::sign_wait));
    CHECK(m.car(kN57Car, "profiles"));
    CHECK(m.diesel());
    // the N57 file: boost_abs ambient rail intake gear_oil_dde soot dpf_dp dpf_km egt oil_dde regen_mode dpf_dp_obd dpf_in_obd
    // regen_obd
    // + gearbox gear_oil
    CHECK(m.values("V1 5000 0 26420 0 11180 0 22010 0 350 0 950 0 184 0 120 0 3120 0 4120 -1 0 -1 0 -1 0 -1 0 0 10 0 860\n"));
    CHECK(m.get(kBoost).ok && m.get(kBoost).tenths == 15);         // 2642 - 1118 hPa = 1.5 bar
    CHECK(m.get(kRail).tenths == 2201);                              // 2201 bar = 220.1 MPa
    CHECK(m.get(kGearOil).tenths == 860);                            // the gearbox's own value first
    CHECK(m.get(kSoot).ok && !m.get(kSoot).guess && m.get(kSoot).tenths == 184);
    CHECK(m.get(kEngineOil).tenths == 1020);                         // no answer from the sensor yet: iDrive's value
    CHECK(m.get(kRegen).ok && m.get(kRegen).tenths == 1);
    scene("diesel", m);
    // the Engine screen: the first ten values this car has, one on the dial, then the tiles
    CHECK(id(m, Plan::dial_caption) == unsigned(Plan::dial_words) + 2 * kCoolant && id(m, Plan::dial) == unsigned(Plan::level) + 18);
    CHECK(id(m, Plan::big) == pairImage(Plan::big_pair, 0, ' ', '8') && id(m, Plan::big + 1) == pairImage(Plan::big_pair, 0, '8', ' '));
    CHECK(tile(m, 2, 1) == unsigned(Plan::caption) + 2 * kBoost && tile(m, 2, 0) == unsigned(Plan::ring) + 14);   // 1.5 of 2.5
    CHECK(tile(m, 2, 2) == pairImage(Plan::pair, 0, '1', '.') && tile(m, 2, 3) == pairImage(Plan::pair, 0, '5', ' '));
    CHECK(tile(m, 0, 2) == pairImage(Plan::pair, 0, '1', '0') && tile(m, 0, 3) == pairImage(Plan::pair, 0, '2', ' '));
    CHECK(tile(m, 3, 1) / 2 == (unsigned(Plan::caption) + 2 * kIntake) / 2);
    CHECK(id(m, Plan::shell) == unsigned(Plan::shell_image) - 1 && id(m, Plan::hint) == unsigned(Plan::hint_image) - 1);
    Key keys[1 + Plan::tiles];
    const unsigned room = 1 + Plan::tiles;
    CHECK(m.engineValues(keys, room) == 10);
    CHECK(keys[0] == kCoolant && keys[1] == kEngineOil && keys[2] == kGearOil && keys[3] == kBoost && keys[4] == kIntake &&
          keys[5] == kRail && keys[9] == kCabin);
    CHECK(id(m, Plan::status) == unsigned(Plan::faultsum));            // not read yet
    // the ticks choose: without coolant the oil is on the dial; three digits come from the shifted pictures
    m.hide(1u << kCoolant);
    CHECK(id(m, Plan::dial_caption) == unsigned(Plan::dial_words) + 2 * kEngineOil);
    CHECK(id(m, Plan::big) == unsigned(Plan::big_first) + 1 && id(m, Plan::big + 1) == unsigned(Plan::big_second) + 2);
    m.hide((1u << kTileKeys) - 1);                                    // nothing ticked: an empty dial, no waiting words
    CHECK(id(m, Plan::dial) == unsigned(Plan::sign_blank) && tile(m, 0, 1) == unsigned(Plan::caption_blank));
    m.hide(0);
    // the DPF screen
    m.press(Model::kDpf);
    CHECK(m.screen() == Model::kDpf && m.scanWanted() == 0);
    scene("dpf", m);
    CHECK(id(m, Plan::big) == pairImage(Plan::big_pair, 0, '1', '8') && id(m, Plan::big + 1) == pairImage(Plan::big_pair, 0, '.', '4'));
    CHECK(id(m, Plan::dial_caption) == unsigned(Plan::dial_words) + 2 * kSoot && id(m, Plan::dial) == unsigned(Plan::level) + 11);
    CHECK(tile(m, 0, 1) == unsigned(Plan::caption_blank) && tile(m, 5, 1) == unsigned(Plan::caption_blank));
    CHECK(tile(m, 6, 1) == unsigned(Plan::caption) + 2 * kDpfDp && tile(m, 7, 1) == unsigned(Plan::caption) + 2 * kDpfKm);
    CHECK(id(m, Plan::status) == unsigned(Plan::regen) + 1);          // regenerating
    CHECK(id(m, Plan::shell) == unsigned(Plan::shell_image) + 1 && id(m, Plan::core) == unsigned(Plan::core_image) + 4);
    // no reading of this visit yet: the loading screen with iDrive's own values, whatever is left from before
    CHECK(m.readSince(5000) && !m.readSince(5001));
    m.load(true);
    CHECK(id(m, Plan::dial) == unsigned(Plan::sign_wait) && id(m, Plan::big) == unsigned(Plan::big_pair));
    CHECK(id(m, Plan::dial_caption) == unsigned(Plan::dial_words) - 1 && id(m, Plan::shell) == unsigned(Plan::shell_image) - 1);
    CHECK(id(m, Plan::tiles_first + 1) == unsigned(Plan::caption) + 2 * kCoolant);
    CHECK(m.engineValues(keys, room) == 6 && keys[2] == kBattery && keys[5] == kCabin);
    m.load(false);
    CHECK(id(m, Plan::dial) == unsigned(Plan::level) + 11);
    // its button switched off: nothing opens, and nothing of the DPF is read
    const unsigned all = m.readMask();
    m.press(Model::kEngine);
    m.hide(Model::kDpfButton);
    m.press(Model::kDpf);
    CHECK(m.screen() == Model::kEngine && !m.dpfScreen() && m.readMask() != all && !(m.readMask() & (1u << 5)));
    m.hide(0);
    CHECK(m.dpfScreen() && m.readMask() == all);
    // a value the reader has not read yet keeps what is shown
    CHECK(m.values("V1 5500 -1 0 -1 0 0 22000 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0\n"));
    CHECK(m.get(kBoost).tenths == 15);
    // broken records change nothing
    CHECK(!m.values("V1 5500 0 1\n"));
    CHECK(!m.values("V2 5500\n"));
    CHECK(m.get(kBoost).tenths == 15);
    // hot coolant turns red
    m.cds(kCoolant, 1160);
    CHECK(id(m, Plan::dial) == unsigned(Plan::level) + 2 * Plan::colour_step + 29);
    // hot engine oil too, in its own digits
    m.cds(kEngineOil, 1450);
    CHECK(tile(m, 0, 2) == pairImage(Plan::pair, 1, '1', '4') && tile(m, 0, 0) == unsigned(Plan::ring) + 2 * Plan::colour_step + 23);
    scene("diesel-hot", m);
}

// the engine's own oil sensor and its word for a regeneration
static void testDieselWords() {
    Model m;
    cdsValues(m);
    CHECK(m.car(kN57Car, "profiles"));
    m.press(Model::kDpf);
    // 94.0 C from the sensor, iDrive says 102; the operating mode without bit 1; the OBD status is not believed then
    CHECK(m.values("V1 5000 0 26420 0 11180 0 22010 0 350 0 950 0 184 0 120 0 3120 0 4120 0 940 0 1048577 -1 0 -1 0 0 10 0 860\n"));
    CHECK(m.get(kEngineOil).tenths == 940);
    CHECK(m.get(kRegen).ok && !m.get(kRegen).tenths && id(m, Plan::status) == unsigned(Plan::regen));
    // hot exhaust alone starts nothing
    CHECK(m.values("V1 6000 0 26420 0 11180 0 22010 0 350 0 950 0 184 0 120 0 3120 0 6120 0 940 0 1048577 -1 0 -1 0 0 0 0 860\n"));
    CHECK(!m.get(kRegen).tenths);
    // the word starts it, hot exhaust carries it on when the word goes early, cooling down ends it
    CHECK(m.values("V1 7000 0 26420 0 11180 0 22010 0 350 0 950 0 184 0 120 0 3120 0 6120 0 940 0 1310722 -1 0 -1 0 0 0 0 860\n"));
    CHECK(m.get(kRegen).tenths == 1 && id(m, Plan::status) == unsigned(Plan::regen) + 1);
    CHECK(m.values("V1 8000 0 26420 0 11180 0 22010 0 350 0 950 0 184 0 120 0 3120 0 5900 0 940 0 1048577 -1 0 -1 0 0 0 0 860\n"));
    CHECK(m.get(kRegen).tenths == 1);
    CHECK(m.values("V1 9000 0 26420 0 11180 0 22010 0 350 0 950 0 184 0 120 0 3120 0 4400 0 0 0 1048577 -1 0 -1 0 0 0 0 860\n"));
    CHECK(!m.get(kRegen).tenths);
    CHECK(m.get(kEngineOil).tenths == 1020);                         // zero degrees: the sensor says nothing
    // a regeneration that succeeds under load: the distance starts again and ends it, though the exhaust stays hot
    const char* burn = "V1 %d 0 26420 0 11180 0 22010 0 350 0 950 0 184 0 120 0 %d 0 5900 0 940 0 %d -1 0 -1 0 0 0 0 860\n";
    char record[200];
    snprintf(record, sizeof record, burn, 10000, 3120, 1310722);
    CHECK(m.values(record) && m.get(kRegen).tenths == 1);
    snprintf(record, sizeof record, burn, 11000, 2, 1310722);        // done, the word still up: not a new one
    CHECK(m.values(record) && !m.get(kRegen).tenths && m.values(record) && !m.get(kRegen).tenths);
    snprintf(record, sizeof record, burn, 12000, 4, 1048577);
    CHECK(m.values(record) && !m.get(kRegen).tenths);
    snprintf(record, sizeof record, burn, 13000, 6, 1310722);        // the word comes again: the next one
    CHECK(m.values(record) && m.get(kRegen).tenths == 1);
    // second sources (4 the gearbox oil copy, 11 to 13 the OBD-II PIDs) are asked for only while the first are missing
    CHECK(m.readMask() == (((1u << 15) - 1) & ~(1u << 4 | 7u << 11)));
    Model fresh;
    CHECK(fresh.car(kN57Car, "profiles") && fresh.readMask() == (1u << 15) - 1);
}

static void testFaults() {
    Model m;
    cdsValues(m);
    CHECK(m.car(kN57Car, "profiles"));
    m.press(Model::kFaults);
    CHECK(m.screen() == Model::kFaults && m.scanWanted() == 1 && !m.scanned());
    scene("faults-reading", m);
    CHECK(id(m, Plan::fault_headers) == unsigned(Plan::header) + 3 && id(m, Plan::dial) == unsigned(Plan::sign_scanning));
    CHECK(id(m, Plan::tiles_first + 1) == unsigned(Plan::caption_blank));   // the values are blank on the fault screen
    const char* record =
        "F1 1 9000 2\nU 12 read 00 0 5\nD 4A1B2C 08\nD 0D1E2F 09\nD 482A10 24\nD 1F2E3D 08\nD 0A0B0C 08\n"
        "U 18 silent 00 0 0\n";
    CHECK(m.faults(record));
    CHECK(m.scanned());
    const UnitFaults& e = m.unitFaults(0);
    CHECK(e.count == 5 && e.codes[0].code == 0x0D1E2F);               // the active one first
    CHECK(codeState(0x24) == 2 && codeState(0x09) == 0 && codeState(0x08) == 1);
    scene("faults", m);
    CHECK(id(m, Plan::fault_headers) == unsigned(Plan::header) + 15);
    CHECK(id(m, Plan::fault_headers + 1) == unsigned(Plan::header) + 1);   // the gearbox did not answer
    CHECK(id(m, Plan::fault_units) == unsigned(Plan::unit) && id(m, Plan::fault_units + 1) == unsigned(Plan::unit) + 1);
    CHECK(id(m, Plan::fault_first) == unsigned(Plan::hexpair) + 0x0D && tile(m, 0, 2) == unsigned(Plan::hexpair) + 0x1E &&
          tile(m, 0, 3) == unsigned(Plan::hexpair) + 0x2F);
    CHECK(tile(m, 0, 1) == unsigned(Plan::code) && tile(m, 0, 0) == unsigned(Plan::ring_blank));   // active: red
    CHECK(id(m, Plan::dial) == unsigned(Plan::sign_some) && id(m, Plan::big + 1) == unsigned(Plan::big_second) + 5 * 11 + 10);
    CHECK(m.pages() == 2);
    m.press(Model::kFaults);
    CHECK(m.screen() == Model::kFaults && m.page() == 1);
    scene("faults-page2", m);
    CHECK(id(m, Plan::fault_first) == unsigned(Plan::hexpair) + 0x0A);
    CHECK(id(m, Plan::fault_first + 2) == unsigned(Plan::hexpair_blank));
    m.press(Model::kFaults);
    CHECK(m.screen() == Model::kFaults && m.page() == 0 && m.scanWanted() == 1);   // after the last page the first, no new scan
    m.press(Model::kEngine);
    CHECK(m.screen() == Model::kEngine && id(m, Plan::fault_units) == unsigned(Plan::unit_blank));
    CHECK(id(m, Plan::status) == unsigned(Plan::faultsum) + 6);              // 5 codes
    m.press(Model::kFaults);
    CHECK(m.scanWanted() == 2 && !m.scanned());                                    // opening the screen asks again
    // the page reads a whole record only when its first line names another scan
    CHECK(m.hasFaults("F1 1 9000 2") && !m.hasFaults("F1 2 9000 2") && !m.hasFaults("F1 1 9500 2"));
    CHECK(!m.hasFaults("") && !m.hasFaults("F1") && !m.hasFaults("F1 1") && !m.hasFaults("V1 1 9000 2"));
    CHECK(!m.faults("U 12 read 00 0 0\n"));                                        // no F1 line: refused
    CHECK(!m.faults("F1 2 1 1\nX\n"));
    // the record the page has already (same scan, same time) is taken without reading it again; a newer one is read
    CHECK(m.faults(record) && m.unitFaults(0).count == 5 && m.unitFaults(0).codes[0].code == 0x0D1E2F);
    CHECK(m.faults("F1 1 9500 2\nU 12 read 00 0 1\nD 4A1B2C 08\nU 18 silent 00 0 0\n") && m.unitFaults(0).count == 1);
    m.newVisit();                                                                  // a new visit knows no record
    CHECK(!m.hasFaults("F1 1 9500 2") && !m.hasFaults("F1 0 0 2"));
    CHECK(m.car(kN57Car, "profiles") && m.faults("F1 1 9500 2\nU 12 read 00 0 1\nD 4A1B2C 08\nU 18 silent 00 0 0\n"));
    CHECK(m.unitFaults(0).count == 1 && m.lastScan() == 1);
}

// myNBT 1.3.0's rule: only a whole, empty reply from every unit the car has is "no fault codes"
static void testHonestFaults() {
    Model m;
    cdsValues(m);
    CHECK(m.car(kN57Car, "profiles"));
    m.press(Model::kFaults);
    CHECK(m.faults("F1 1 9000 2\nU 12 read 00 0 0\nU 18 read 00 0 0\n"));
    CHECK(id(m, Plan::dial) == unsigned(Plan::sign_clean));
    scene("faults-none", m);
    m.press(Model::kEngine);
    CHECK(m.screen() == Model::kEngine && m.allRead());
    CHECK(id(m, Plan::status) == unsigned(Plan::faultsum) + 1);              // no fault codes
    m.press(Model::kFaults);
    CHECK(m.faults("F1 2 9000 2\nU 12 read 00 2 0\nU 18 read 00 0 0\n"));     // the engine's reply was cut
    CHECK(id(m, Plan::fault_headers) == unsigned(Plan::header) + 5);             // incomplete reply
    CHECK(m.faults("F1 2 9001 2\nU 12 read 00 4 1\nD 4A1B2C 08\nU 18 read 00 0 0\n"));   // statuses not covered
    CHECK(id(m, Plan::fault_headers) == unsigned(Plan::header) + 6);             // incomplete, codes so far
    CHECK(id(m, Plan::fault_first) == unsigned(Plan::hexpair) + 0x4A);           // the code that came is listed
    CHECK(m.faults("F1 2 9002 2\nU 12 read 00 0 0\nU 18 unreachable 31 0 0\n"));
    scene("faults-unreachable", m);
    CHECK(id(m, Plan::fault_headers + 1) == unsigned(Plan::header) + 4);         // not reachable
    CHECK(id(m, Plan::dial) == unsigned(Plan::sign_partial));                    // no green check then
    m.press(Model::kEngine);
    CHECK(m.screen() == Model::kEngine);
    CHECK(id(m, Plan::status) == unsigned(Plan::faultsum) + 68);             // not all units read
    m.press(Model::kFaults);
    CHECK(m.faults("F1 3 9000 2\nU 12 read 00 2 0\nU 18 read 00 0 0\n"));
    m.press(Model::kEngine);
    CHECK(id(m, Plan::status) == unsigned(Plan::faultsum) + 67);             // fault list incomplete
    // a V8's second engine unit counts with the first: its codes, and its silence
    Model twin;
    cdsValues(twin);
    CHECK(twin.car("I1 12 known 000000 N63TU_R0 engine-v8-twin.cfg\nI1 18 known 000000 GSB231 gearbox-zf8hp.cfg\n", "profiles"));
    twin.press(Model::kFaults);
    CHECK(twin.faults("F1 1 9000 3\nU 12 read 00 0 0\nU 13 read 00 0 1\nD 4A1B2C 08\nU 18 read 00 0 0\n"));
    CHECK(twin.totalCodes() == 1 && twin.unitFaults(0).codes[0].code == 0x4A1B2C);
    CHECK(id(twin, Plan::dial) == unsigned(Plan::sign_one) && id(twin, Plan::fault_headers) == unsigned(Plan::header) + 11);
    CHECK(twin.faults("F1 1 9001 3\nU 12 read 00 0 1\nD 4A1B2C 08\nU 13 read 00 0 1\nD 0D1E2F 09\nU 18 read 00 0 0\n"));
    CHECK(twin.totalCodes() == 2 && twin.unitFaults(0).codes[0].code == 0x0D1E2F);   // sorted together: the active one first
    CHECK(twin.faults("F1 1 9002 3\nU 12 read 00 0 0\nU 13 silent 00 0 0\nU 18 read 00 0 0\n"));
    CHECK(!twin.allRead() && id(twin, Plan::dial) == unsigned(Plan::sign_partial));
    CHECK(twin.faults("F1 1 9003 3\nU 12 silent 00 0 0\nU 13 read 00 0 1\nD 4A1B2C 08\nU 18 read 00 0 0\n"));
    CHECK(twin.totalCodes() == 1 && !twin.allRead());
    CHECK(twin.faults("F1 1 9004 3\nU 12 silent 00 0 0\nU 13 silent 00 0 0\nU 18 read 00 0 0\n"));
    CHECK(twin.unitFaults(0).state == UnitFaults::kSilent && !twin.allRead());
    CHECK(twin.faults("F1 1 9005 3\nU 12 read 00 0 0\nU 13 read 00 0 0\nU 18 read 00 0 0\n"));
    CHECK(twin.allRead() && id(twin, Plan::dial) == unsigned(Plan::sign_clean));
    // a car without a gearbox unit (manual): the gearbox's silence does not keep "no fault codes" away
    Model manual;
    cdsValues(manual);
    CHECK(manual.car("I1 12 known 0F1EF0 D73N57E0 engine-dde7-n57.cfg\nI1 18 silent 000000 - gearbox-generic.cfg\n",
                     "profiles"));
    CHECK(manual.noGearbox());
    manual.press(Model::kFaults);
    CHECK(manual.faults("F1 1 9000 2\nU 12 read 00 0 0\nU 18 silent 00 0 0\n"));
    manual.press(Model::kEngine);
    CHECK(id(manual, Plan::status) == unsigned(Plan::faultsum) + 1);
}

static void testPetrol() {
    Model m;
    cdsValues(m);
    CHECK(m.car("I1 12 known 0F1A3C MEVD1724 engine-mevd1724.cfg\nI1 18 known 0F14B8 GKEB23TU gearbox-zf8hp.cfg\n", "profiles"));
    CHECK(!m.diesel());
    scene("petrol", m);
    CHECK(id(m, Plan::dial) == unsigned(Plan::level) + 18);                   // coolant 88 °C on the dial
    m.press(Model::kDpf);                                                      // no DPF screen on a petrol
    CHECK(!m.dpfScreen() && m.screen() == Model::kEngine);
}

// iDrive's battery value can be 255, not known (dash.hpp does not pass it on): then the engine unit's figure shows,
// and it is asked for only while iDrive gives none
static void testBattery() {
    Model m;
    CHECK(m.car("I1 12 known 0F1FA0 D70BX7A0 engine-dde7-bx7.cfg\nI1 18 known 0F14B0 GSB231 gearbox-zf8hp.cfg\n", "profiles"));
    const unsigned soc = 1u << 11;                                     // battery_soc's place in the file
    CHECK(!m.get(kBattery).ok && (m.readMask() & soc));
    CHECK(m.values("V1 5000 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 0 750 -1 0 -1 0 -1 0 -1 0\n"));
    CHECK(m.get(kBattery).ok && m.get(kBattery).tenths == 750);
    m.hide(1u << kBattery);
    CHECK(!(m.readMask() & soc));
    m.hide(0);
    m.cds(kBattery, 760);                                              // iDrive's own value first
    CHECK(m.get(kBattery).tenths == 760 && !(m.readMask() & soc));
}

// a reader value older than ten seconds (or three of its periods) is shown as "--", whatever the record still says
static void testStale() {
    Model m;
    CHECK(m.car(kN57Car, "profiles"));
    m.clock(5000);
    CHECK(m.values("V1 5000 0 26420 0 11180 0 22010 0 350 0 950 0 184 0 120 0 3120 0 4120 -1 0 -1 0 -1 0 -1 0 0 10 0 860\n"));
    CHECK(m.get(kBoost).ok && m.get(kRail).ok);
    m.clock(14000);
    CHECK(m.get(kBoost).ok);                                          // 9 s old
    m.clock(15001);
    CHECK(!m.get(kBoost).ok && !m.get(kRail).ok);                    // over 10 s: dashes
    CHECK(m.get(kGearOil).ok && m.get(kGearOil).tenths == 950);      // the gearbox's value is old: the DDE's copy
    CHECK(m.get(kDpfKm).ok);                                         // read every 60 s: good for 3 minutes
    m.clock(185001);
    CHECK(!m.get(kDpfKm).ok);
    // a new record that only repeats -1 keeps a value's own time, so it does not come back to life
    CHECK(m.values("V1 190000 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0\n"));
    m.clock(190000);
    CHECK(!m.get(kRail).ok);
    CHECK(m.values("V1 190000 -1 0 -1 0 0 22000 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0 -1 0\n"));
    CHECK(m.get(kRail).ok && m.get(kRail).tenths == 2200);
    CHECK(tile(m, 2, 0) == unsigned(Plan::ring) && tile(m, 2, 2) == pairImage(Plan::pair, 0, '-', '-'));   // boost: "--"
}

// the ignition guard (dash.hpp): with the engine not running the page asks the car for nothing and says so; iDrive's
// own values stay, the reader's do not show, and the fault screen draws no codes
static void testEngineWait() {
    Model m;
    cdsValues(m);
    m.waitEngine(true);
    scene("engine-off", m);
    CHECK(id(m, Plan::dial) == unsigned(Plan::sign_engine_off));
    CHECK(id(m, Plan::tiles_first + 1) == unsigned(Plan::caption) + 2 * kCoolant);   // CDS tiles still show
    CHECK(m.car(kN57Car, "profiles"));
    CHECK(m.values("V1 5000 0 26420 0 11180 0 22010 0 350 0 950 0 184 0 120 0 3120 0 4120 -1 0 -1 0 -1 0 -1 0 0 10 0 860\n"));
    CHECK(id(m, Plan::dial) == unsigned(Plan::sign_engine_off));
    CHECK(id(m, Plan::big) == unsigned(Plan::big_pair));                          // no soot from the reader
    m.press(Model::kFaults);
    CHECK(m.faults("F1 1 9000 2\nU 12 read 00 0 1\nD 4A1B2C 08\nU 18 read 00 0 0\n"));
    CHECK(id(m, Plan::dial) == unsigned(Plan::sign_engine_off));
    CHECK(id(m, Plan::fault_first) == unsigned(Plan::hexpair_blank));
    m.waitEngine(false);                                                          // the engine runs: as before
    CHECK(id(m, Plan::dial) == unsigned(Plan::sign_one) && id(m, Plan::hint) == unsigned(Plan::hint_image));
    CHECK(id(m, Plan::fault_first) == unsigned(Plan::hexpair) + 0x4A);
}

static void testBadCar() {
    Model m;
    CHECK(!m.car("I1 12 known 0F1EF0 D73N57E0 ../etc/passwd\nI1 18 known 0 - gearbox-zf8hp.cfg\n", "profiles"));
    CHECK(!m.car("I1 12 known 0F1EF0 D73N57E0 missing.cfg\nI1 18 known 0 - gearbox-zf8hp.cfg\n", "profiles"));
    CHECK(!m.car("garbage", "profiles"));
    CHECK(!m.carKnown());
    CHECK(!m.values("V1 1 0 1\n") && !m.faults("F1 1 1 0\n"));
}

int main(int argc, char** argv) {
    scenes = argc > 1 ? argv[1] : 0;
    testFormat();
    testDiesel();
    testDieselWords();
    testFaults();
    testHonestFaults();
    testPetrol();
    testBattery();
    testBadCar();
    testEngineWait();
    testStale();
    printf("%u page checks, %u failed; the model is %u bytes\n", checks, failed, unsigned(sizeof(Model)));
    return failed ? 1 : 0;
}
