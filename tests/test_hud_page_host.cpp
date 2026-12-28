// SPDX-License-Identifier: GPL-3.0-only
// nbt-hud's iDrive page inside the platform's whole page life on a PC (platform/wrapper-page/test_hmi_host.hpp stands
// in for iDrive): the startup guard, focus, the 150 ms tick, the service's status line and the toolbar button that
// switches the HUD rpm. Checks the pictures iDrive gets and the draw file the service reads.
#define NBTHUD_PAGE_STATUS "status.txt"
#define NBTHUD_PAGE_DRAW "draw"
#define NBTHUD_PAGE_BAR_ACK "bar-ack"
#define NBTHUD_PAGE_GEAR "gear"
#define NBTHUD_PAGE_BAR_RPM "bar-rpm"
#define NBTHUD_PAGE_GEAR_NOW "gear-now"
#define NBTHUD_PAGE_GEAR_AFTER_MS 10
#define NBTHUD_PAGE_HOME "."
#include "platform/wrapper-page/test_hmi_host.hpp"
#include <string>
namespace page_runtime {
static uint64_t simulated_ms = 1000;
static uint64_t testTime() { return simulated_ms; }
}
#define now_ms testTime
#include "platform/wrapper-page/page.cpp"
#include "platform/wrapper-page/visit.cpp"
#include "platform/wrapper-page/subscriptions.cpp"
#include "platform/wrapper-page/tick.cpp"
#include "apps/nbt-hud/page/hud_screen.hpp"
#undef now_ms

TEST_WRAPPER_FILES("hud.so", "HUD");
using namespace wrapper_page;
using page_runtime::simulated_ms;
using hud_page::Plan;

#include <atomic>
// the OPTION pages' work on the dispatcher, apart from the page's ticks
static std::atomic<bmw::Runnable*> side(0);
static void sidePost(bmw::PluginApp&, bmw::Runnable* task) { assert(!side.exchange(task)); }

static void runSide() {
    for (unsigned i = 0; i < 200 && !side.load(); ++i) usleep(10000);
    bmw::Runnable* task = side.exchange(0);
    assert(task);
    task->run();
}

static void write(const char* path, const char* text) {
    FILE* f = fopen(path, "w");
    assert(f && fputs(text, f) >= 0 && !fclose(f));
}

static void tick(unsigned count = 1) {
    for (unsigned i = 0; i < count; ++i) {
        simulated_ms += 150;
        bmw::dispatch();
    }
}

static unsigned model(unsigned m) {
    if (bmw::models[m]) return bmw::models[m];
    unsigned installed[Plan::models];
    HudScreen().blank(installed);
    return installed[m - Plan::first];
}

// the pictures shown now, for tools/page_preview.py (only with a folder, a full path, as the argument)
static const char* scenes = 0;
static void scene(const char* name) {
    if (!scenes) return;
    char path[512];
    snprintf(path, sizeof path, "%s/%s.ids", scenes, name);
    FILE* f = fopen(path, "w");
    assert(f);
    for (unsigned m = Plan::first; m < unsigned(Plan::first + Plan::models); ++m) fprintf(f, "%u %u\n", m, model(m));
    fclose(f);
}

static void gearIs(const unsigned short* json, const char* file) {
    const bmw::CdsDelegate& d = bmw::properties[0].handler;
    assert(d.function(d.object, bmw::BasicString<unsigned short>(json)));
    char text[16] = "";
    FILE* f = fopen("gear-now", "r");
    assert(f && fgets(text, sizeof text, f) && !fclose(f) && !strcmp(text, file));
}

// the one rpm ticked in HUD settings > Bar max rpm, or 0 when it is not exactly one
static int barTicked() {
    int rpm = 0, ticks = 0;
    for (unsigned i = 0; i < unsigned(hud::kBarRpmCount); ++i)
        if (bmw::model_bools[hud_page::OptionIds::bar_rpm_tick + i]) { rpm = hud::barRpmAt(i); ++ticks; }
    return ticks == 1 ? rpm : 0;
}

// the one gear entry ticked in HUD settings > Config: 'N' for No gear, or 0 when it is not exactly one
static char gearTicked() {
    typedef hud_page::OptionIds Ids;
    static const unsigned ticks[] = {Ids::gear_none_tick, Ids::gear_a_tick, Ids::gear_b_tick, Ids::gear_c_tick};
    char which = 0;
    int count = 0;
    for (unsigned i = 0; i < 4; ++i) if (bmw::model_bools[ticks[i]]) { which = "NABC"[i]; ++count; }
    return count == 1 ? which : 0;
}

int main(int argc, char** argv) {
    scenes = argc > 1 ? argv[1] : 0;
    char dir[] = "/tmp/nbthud-page-XXXXXX";
    assert(mkdtemp(dir) && !chdir(dir));
    library("hud");
    write("armed", "1\n");
    bmw::expected = 0;                           // the page itself shows no CDS property: the service reads the rpm
    page_runtime::OptionPages::poster() = &sidePost;
    write("gear-now", "8\n");                    // from before iDrive's restart
    bmw::IDispatcher dispatcher;
    bmw::Bundle bundle;
    assert(wrapper_page::allow());
    HudScreen hud;
    Page page(dispatcher, "test", bundle, bundle, hud);
    assert(page.start());
    // the gear, asked for once without the page being shown, goes to the service's file at each change
    assert(access("gear-now", F_OK) != 0);
    runSide();
    assert(bmw::subscriptions == 1 && !strcmp(bmw::properties[0].name, "driving.gear") && !bmw::properties[0].interval_ms);
    static const unsigned short third[] = {'{','"','g','e','a','r','"',':','7','}',0};
    static const unsigned short sixth[] = {'{','"','g','e','a','r','"',':','1','0','}',0};
    static const unsigned short error[] = {'{','}',0};
    gearIs(third, "7\n"); gearIs(sixth, "10\n"); gearIs(error, "0\n");
    simulated_ms = 4100;
    bmw::setFocus(true);
    tick(4);
    // no service yet: "not running", the HUD rpm off
    assert(model(Plan::title) == unsigned(Plan::title_image));
    assert(model(Plan::state) == unsigned(Plan::state_image) + hud::kCodeNotRunning);
    assert(model(Plan::switch_line) == unsigned(Plan::switch_image));
    // the service listens
    write("status.txt", "code=2 state=listening why=listen only rpm=812 up_s=30\n");
    tick(4);
    assert(model(Plan::state) == unsigned(Plan::state_image) + hud::kCodeListening);
    scene("listening");
    // the toolbar button switches the HUD rpm on: the draw file appears, the line says so
    assert(bmw::refresh.function(bmw::refresh.object, bmw::Parcel()));
    tick(2);
    assert(access("draw", F_OK) == 0 && hud.on());
    assert(model(Plan::switch_line) == unsigned(Plan::switch_image) + 1);
    // the service draws (its line keeps changing, every 2 s)
    for (int s = 32; s < 40; s += 2) {
        char line[96];
        snprintf(line, sizeof line, "code=3 state=drawing why=drawing rpm=1500 up_s=%d\n", s);
        write("status.txt", line);
        tick(14);
    }
    assert(model(Plan::state) == unsigned(Plan::state_image) + hud::kCodeDrawing);
    scene("drawing");
    // the cluster stays silent: the page does not claim the HUD shows it
    write("status.txt", "code=12 state=drawing why=drawing rpm=1500 up_s=40\n");
    tick(4);
    assert(model(Plan::state) == unsigned(Plan::state_image) + hud::kCodeNoAnswer);
    scene("no-answer");
    // the phone guides: the page says why the HUD rpm is away
    write("status.txt", "code=4 state=waiting why=phone rpm=1500 up_s=40\n");
    tick(4);
    assert(model(Plan::state) == unsigned(Plan::state_image) + hud::kCodePhone);
    scene("phone");
    // the line stands still for 6 s: the service is gone
    tick(45);
    assert(model(Plan::state) == unsigned(Plan::state_image) + hud::kCodeNotRunning);
    // a stopped service's last line stays readable
    write("status.txt", "code=10 state=stopped\n");
    tick(60);
    assert(model(Plan::state) == unsigned(Plan::state_image) + hud::kCodeStopped);
    // a garbled line shows "not running", never a picture out of range
    write("status.txt", "code=99 nonsense\n");
    tick(4);
    assert(model(Plan::state) == unsigned(Plan::state_image) + hud::kCodeNotRunning);
    // off again; leaving and coming back keeps what the file says
    assert(bmw::refresh.function(bmw::refresh.object, bmw::Parcel()));
    tick(2);
    assert(access("draw", F_OK) != 0 && !hud.on() && model(Plan::switch_line) == unsigned(Plan::switch_image));
    bmw::setFocus(false);
    write("draw", "1\n");                        // the installer switched it on meanwhile
    bmw::setFocus(true);
    tick(4);
    assert(hud.on() && model(Plan::switch_line) == unsigned(Plan::switch_image) + 1);
    // OPTION > HUD settings > About: the version, simex31, the credits and the licence, filled each time it comes into view
    write("version", "0.9.0\n");
    write("build-id", "1a2b3c4d 2026-12-27\n");
    bmw::shown(hud_page::OptionIds::about);
    runSide();
    const unsigned line = hud_page::OptionIds::about_line;
    assert(!strcmp(bmw::model_texts[line], "Version 0.9.0, build 1a2b3c4d 2026-12-27"));
    assert(!strcmp(bmw::model_texts[line + 1], "Built by simex31, github.com/simex31"));
    assert(strstr(bmw::model_texts[line + 2], "Credits: valinet"));
    assert(strstr(bmw::model_texts[line + 5], "GPL-3.0"));
    for (unsigned i = 0; i < unsigned(hud_page::OptionIds::about_lines); ++i)   // iDrive cuts a longer line
        assert(bmw::model_texts[line + i][0] && strlen(bmw::model_texts[line + i]) <= 46);
    // HUD settings > Config: the bar's checkbox is a file, unticked at first; one gear entry is always ticked, No gear at first
    typedef hud_page::OptionIds Ids;
    bmw::shown(Ids::config);
    runSide();
    assert(bmw::model_bools[Ids::bar_ack_tick] == 0 && access("bar-ack", F_OK) != 0);
    assert(strstr(bmw::model_texts[Ids::config_line], "does not move"));
    assert(gearTicked() == 'N' && access("gear", F_OK) != 0);
    static const struct { unsigned action; char name; } gears[] = {{Ids::gear_a, 'A'}, {Ids::gear_b, 'B'}, {Ids::gear_c, 'C'}};
    char design[4];
    for (unsigned i = 0; i < 3; ++i)             // each takes the last one's place
        for (int twice = 0; twice < 2; ++twice) {   // pressed again: it stays
            bmw::pressAction(gears[i].action); runSide();
            assert(gearTicked() == gears[i].name);
            assert(page_runtime::first_line("gear", design, sizeof design) && design[0] == gears[i].name);
        }
    for (int twice = 0; twice < 2; ++twice) {
        bmw::pressAction(Ids::gear_none); runSide();
        assert(gearTicked() == 'N' && access("gear", F_OK) != 0);
    }
    bmw::pressAction(Ids::gear_b); runSide();
    unlink("gear");                              // the service's draw guard switched it off
    bmw::shown(Ids::config); runSide();
    assert(gearTicked() == 'N');
    // HUD settings > Bar max rpm: always one ticked, 6000 without a choice
    bmw::shown(Ids::bar_rpm); runSide();
    assert(barTicked() == 6000 && access("bar-rpm", F_OK) != 0);
    for (unsigned i = 0; i < unsigned(hud::kBarRpmCount); ++i) {
        char rpm[8];
        for (int twice = 0; twice < 2; ++twice) {   // pressed again: it stays
            bmw::pressAction(Ids::bar_rpm_pick + i); runSide();
            assert(barTicked() == 6000 + int(i) * 1000 && page_runtime::first_line("bar-rpm", rpm, sizeof rpm));
            assert(atoi(rpm) == barTicked());
        }
    }
    assert(access("bar-rpm.tmp", F_OK) != 0 && access("gear.tmp", F_OK) != 0);   // replaced in one step, nothing left
    write("bar-rpm", "5000\n");                  // an older version's choice, no longer offered
    bmw::shown(Ids::bar_rpm); runSide();
    assert(barTicked() == 6000);
    bmw::pressAction(Ids::bar_ack);
    runSide();
    assert(bmw::model_bools[Ids::bar_ack_tick] == 1 && access("bar-ack", F_OK) == 0);
    bmw::shown(Ids::config);                     // left and opened again: still ticked
    runSide();
    assert(bmw::model_bools[Ids::bar_ack_tick] == 1);
    bmw::pressAction(Ids::bar_ack);
    runSide();
    assert(bmw::model_bools[Ids::bar_ack_tick] == 0 && access("bar-ack", F_OK) != 0);
    assert(access("draw", F_OK) == 0);           // the HUD rpm switch is another file
    page.close();
    printf("hud page life cycle passed; the screen is %u bytes, the page %u\n", unsigned(sizeof(HudScreen)),
           unsigned(sizeof(Page)));
    return 0;
}
