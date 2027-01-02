// SPDX-License-Identifier: GPL-3.0-only
// nbt-hud's iDrive page inside the platform's whole page life on a PC (platform/wrapper-page/test_hmi_host.hpp stands
// in for iDrive): the startup guard, focus, the 150 ms tick, the service's status line and the checkbox that
// switches the HUD rpm. Checks the rows iDrive gets and the draw file the service reads.
#define NBTHUD_PAGE_STATUS "status.txt"
#define NBTHUD_PAGE_DRAW "draw"
#define NBTHUD_PAGE_BAR_ACK "bar-ack"
#define NBTHUD_PAGE_GEAR "gear"
#define NBTHUD_PAGE_LEVER "lever"
#define NBTHUD_PAGE_BAR_RPM "bar-rpm"
#define NBTHUD_PAGE_AREA "area"
#define NBTHUD_PAGE_NAV "nav"
#define NBTHUD_PAGE_GEAR_NOW "gear-now"
#define NBTHUD_PAGE_MODE_NOW "mode-now"
#define NBTHUD_PAGE_GEAR_AFTER_MS 10
#define NBTHUD_PAGE_LOOK_MS 10
#define NBTHUD_PAGE_GEAR_ASK_MS 10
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
using hud_page::MainIds;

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

// the page's own rows, as iDrive has them now
static bool line(int code) { return !strcmp(bmw::model_texts[MainIds::state_line], HudScreen::words(code)); }
static bool ticked() { return bmw::model_bools[MainIds::on_tick] == 1; }

static void gearIs(const unsigned short* json, const char* file) {
    const bmw::CdsDelegate& d = bmw::properties[0].handler;
    assert(d.function(d.object, bmw::BasicString<unsigned short>(json)));
    char text[16] = "";
    FILE* f = fopen("gear-now", "r");
    assert(f && fgets(text, sizeof text, f) && !fclose(f) && !strcmp(text, file));
}

static void modeIs(const unsigned short* json, const char* file) {
    const bmw::CdsDelegate& d = bmw::properties[1].handler;
    assert(d.function(d.object, bmw::BasicString<unsigned short>(json)));
    char text[16] = "";
    FILE* f = fopen("mode-now", "r");
    assert(f && fgets(text, sizeof text, f) && !fclose(f) && !strcmp(text, file));
}

// the one rpm ticked in Display options > Max rpm, or 0 when it is not exactly one
static int barTicked() {
    int rpm = 0, ticks = 0;
    for (unsigned i = 0; i < unsigned(hud::kBarRpmCount); ++i)
        if (bmw::model_bools[hud_page::OptionIds::bar_rpm_tick + i]) { rpm = hud::barRpmAt(i); ++ticks; }
    return ticks == 1 ? rpm : 0;
}

// the one entry ticked in Layout: 'N' for No gear, or 0 when it is not exactly one
static char gearTicked() {
    typedef hud_page::OptionIds Ids;
    static const unsigned ticks[] = {Ids::gear_none_tick, Ids::gear_a_tick, Ids::gear_b_tick, Ids::gear_c_tick, Ids::gear_d_tick};
    char which = 0;
    int count = 0;
    for (unsigned i = 0; i < 5; ++i) if (bmw::model_bools[ticks[i]]) { which = "NABCD"[i]; ++count; }
    return count == 1 ? which : 0;
}

// Diagnostics' looks at the status line end by themselves: runs those still to come, and how many they were
static unsigned runLooks() {
    unsigned looks = 0;
    for (int idle = 0; idle < 5;) {
        usleep(30000);
        if (bmw::Runnable* task = side.exchange(0)) { task->run(); ++looks; idle = 0; } else ++idle;
    }
    return looks;
}

static int leverStarts = 0;
static void countStart() { ++leverStarts; }

int main() {
    char dir[] = "/tmp/nbthud-page-XXXXXX";
    assert(mkdtemp(dir) && !chdir(dir));
    library("hud");
    write("armed", "1\n");
    bmw::expected = 0;                           // the page itself shows no CDS property: the service reads the rpm
    page_runtime::OptionPages::poster() = &sidePost;
    write("gear-now", "8\n");                    // from before iDrive's restart
    write("mode-now", "4\n");
    write("area2", "1\n");
    write("nav", "1\n");
    bmw::IDispatcher dispatcher;
    bmw::Bundle bundle;
    assert(wrapper_page::allow());
    HudScreen hud;
    Page page(dispatcher, "test", bundle, bundle, hud);
    assert(page.start());
    assert(access("gear-now", F_OK) != 0 && access("mode-now", F_OK) != 0 && access("area2", F_OK) != 0 && access("nav", F_OK) != 0);
    // the HUD rpm off: nothing is asked of iDrive
    for (unsigned i = 0; i < 100; ++i) usleep(2000);
    assert(!side.load() && !bmw::subscriptions);
    // on: gear and driving mode, asked for from start without the page being shown, go to the service's files at each
    // change. The engine speed is asked for too, so that the car sends it on MOST
    write("draw", "1\n");
    bmw::expected = 3;
    runSide();
    unlink("draw");
    // the gear and driving mode that stand are asked for until known: iDrive tells changes only
    assert(bmw::properties[0].gets == 1 && bmw::properties[1].gets == 1);
    runSide();
    assert(bmw::properties[0].gets == 2 && bmw::properties[1].gets == 2 && !bmw::properties[2].gets);
    assert(bmw::subscriptions == 3 && !strcmp(bmw::properties[0].name, "driving.gear") && !bmw::properties[0].interval_ms);
    assert(!strcmp(bmw::properties[1].name, "driving.mode") && !bmw::properties[1].interval_ms);
    assert(!strcmp(bmw::properties[2].name, "engine.RPMSpeed") && bmw::properties[2].interval_ms == 500);
    static const unsigned short speed[] = {'{','"','R','P','M','S','p','e','e','d','"',':','7','8','0','}',0};
    assert(bmw::properties[2].handler.function(bmw::properties[2].handler.object, bmw::BasicString<unsigned short>(speed)));
    static const unsigned short third[] = {'{','"','g','e','a','r','"',':','7','}',0};
    static const unsigned short sixth[] = {'{','"','g','e','a','r','"',':','1','0','}',0};
    static const unsigned short sportMode[] = {'{','"','m','o','d','e','"',':','4','}',0};
    static const unsigned short comfortMode[] = {'{','"','m','o','d','e','"',':','2','}',0};
    static const unsigned short error[] = {'{','}',0};
    gearIs(error, "0\n");                        // not known yet: asked again
    modeIs(error, "0\n");
    runSide();
    assert(bmw::properties[0].gets == 3 && bmw::properties[1].gets == 3);
    gearIs(third, "7\n");
    modeIs(sportMode, "4\n");
    runSide();                                   // the look that was on its way: both known now, no more asking
    for (unsigned i = 0; i < 25; ++i) usleep(2000);
    assert(!side.load() && bmw::properties[0].gets == 3 && bmw::properties[1].gets == 3);
    // changes after the answer: the Get's handler has taken the subscription's place. A late empty answer takes nothing away,
    // a 0 does (the ignition off)
    static const unsigned short noGear[] = {'{','"','g','e','a','r','"',':','0','}',0};
    static const unsigned short noMode[] = {'{','"','m','o','d','e','"',':','0','}',0};
    gearIs(sixth, "10\n"); gearIs(error, "10\n"); gearIs(noGear, "0\n"); gearIs(third, "7\n");
    modeIs(comfortMode, "2\n"); modeIs(error, "2\n"); modeIs(noMode, "0\n"); modeIs(sportMode, "4\n");
    simulated_ms = 4100;
    bmw::setFocus(true);
    tick(4);
    // no service yet: "not running", the HUD rpm off
    runSide();
    assert(line(hud::kCodeNotRunning) && !ticked());
    for (int code = 0; code < hud::kCodeCount; ++code)   // one each; the split screen cuts a longer line
        assert(HudScreen::words(code)[0] && strlen(HudScreen::words(code)) <= 23);
    tick(8);
    usleep(50000);
    assert(!side.load());                        // nothing new: iDrive is left alone
    // the service is there, the HUD rpm off
    write("status.txt", "code=2 state=off why=switched off rpm=-1 up_s=30\n");
    tick(4);
    runSide();
    assert(line(hud::kCodeListening));
    // the checkbox switches the HUD rpm on: the draw file appears, the row is ticked
    assert(bmw::refresh.function(bmw::refresh.object, bmw::Parcel()));
    runSide();
    assert(access("draw", F_OK) == 0 && hud.on() && ticked());
    // the service draws (its line keeps changing, every 2 s)
    for (int s = 32; s < 40; s += 2) {
        char line[96];
        snprintf(line, sizeof line, "code=3 state=drawing why=drawing rpm=1500 up_s=%d\n", s);
        write("status.txt", line);
        tick(14);
    }
    runSide();
    assert(line(hud::kCodeDrawing));
    // the cluster stays silent: the page does not claim the HUD shows it
    write("status.txt", "code=12 state=drawing why=drawing rpm=1500 up_s=40\n");
    tick(4);
    runSide();
    assert(line(hud::kCodeNoAnswer));
    // the phone guides: the page says why the HUD rpm is away
    write("status.txt", "code=4 state=waiting why=phone rpm=1500 up_s=40\n");
    tick(4);
    runSide();
    assert(line(hud::kCodePhone));
    // the line stands still for 6 s: the service is gone
    tick(45);
    runSide();
    assert(line(hud::kCodeNotRunning));
    // a stopped service's last line stays readable
    write("status.txt", "code=10 state=stopped\n");
    tick(60);
    runSide();
    assert(line(hud::kCodeStopped));
    // a garbled line shows "not running", never a code out of range
    write("status.txt", "code=99 nonsense\n");
    tick(4);
    runSide();
    assert(line(hud::kCodeNotRunning));
    // off again; leaving and coming back keeps what the file says
    assert(bmw::refresh.function(bmw::refresh.object, bmw::Parcel()));
    runSide();
    assert(access("draw", F_OK) != 0 && !hud.on() && !ticked());
    bmw::setFocus(false);
    write("draw", "1\n");                        // the installer switched it on meanwhile
    bmw::setFocus(true);
    tick(4);
    runSide();
    assert(hud.on() && ticked());
    unlink("draw");                              // switched off elsewhere while the page is shown
    tick(4);
    runSide();
    assert(!hud.on() && !ticked());
    write("draw", "1\n");
    tick(4);
    runSide();
    assert(hud.on() && ticked());
    // the page is left and its last tick taken: what follows takes no ticks, and on a slow PC the page's second try
    // 600 ms after an untaken one would meet it in the harness's queue, which holds one task
    bmw::setFocus(false);
    tick();
    // About: the version, simex31, the credits and the licence, filled each time it comes into view
    write("version", "0.9.0\n");
    write("build-id", "1a2b3c4d 2026-12-27\n");
    bmw::shown(hud_page::OptionIds::about);
    runSide();
    const unsigned about = hud_page::OptionIds::about_line;
    assert(!strcmp(bmw::model_texts[about], "Version 0.9.0, build 1a2b3c4d 2026-12-27"));
    assert(!strcmp(bmw::model_texts[about + 1], "Built by simex31, github.com/simex31"));
    assert(strstr(bmw::model_texts[about + 2], "Credits: valinet"));
    assert(strstr(bmw::model_texts[about + 5], "GPL-3.0"));
    for (unsigned i = 0; i < unsigned(hud_page::OptionIds::about_lines); ++i)   // iDrive cuts a longer line
        assert(bmw::model_texts[about + i][0] && strlen(bmw::model_texts[about + i]) <= 46);
    // Diagnostics: the recognised cluster in words, also when the answer comes while it is open
    {
        const unsigned first = hud_page::OptionIds::cluster_line;
        for (int type = -1; type <= hud::kClusterTypes; ++type) for (int asked = 0; asked < 4; ++asked) for (int state = -1; state < 7; ++state) {
            HudScreen::ClusterLines l;
            HudScreen::clusterLines(type, asked, state, l);
            for (unsigned i = 0; i < 3; ++i) assert(l[i] && strlen(l[i]) <= 23);
            assert(l[0][0]);
        }
        write("status.txt", "code=2 confirm=0 cluster=0 asked=0 hud=0 state=off why=switched off up_s=3\n");
        bmw::shown(hud_page::OptionIds::diagnostics); runSide();
        assert(!strcmp(bmw::model_texts[first], "Cluster: not known") && strstr(bmw::model_texts[first + 2], "switched on"));
        write("status.txt", "code=14 confirm=0 cluster=0 asked=1 hud=0 state=aside up_s=4\n");
        runSide();                               // the look that comes by itself
        assert(!strcmp(bmw::model_texts[first], "Cluster: being asked") && !bmw::model_texts[first + 2][0]);
        write("status.txt", "code=3 confirm=2 cluster=1 asked=2 hud=1 state=drawing up_s=5\n");
        runSide();
        assert(!strcmp(bmw::model_texts[first], "Cluster: 6WA-full") && !strcmp(bmw::model_texts[first + 2], "HUD: on"));
        write("status.txt", "code=2 confirm=0 cluster=1 asked=0 hud=0 state=off up_s=6\n");
        runSide();
        assert(!strcmp(bmw::model_texts[first + 2], "As at the last start"));
        write("status.txt", "code=16 confirm=2 cluster=6 asked=2 hud=3 state=aside up_s=7\n");
        runSide();
        assert(!strcmp(bmw::model_texts[first], "Cluster: 6WB") && strstr(bmw::model_texts[first + 2], "none in this car"));
        for (int looks = 0; looks < 12; ++looks) runSide();          // the line stands still: the service is gone
        assert(strstr(bmw::model_texts[first], "not running") && !bmw::model_texts[first + 1][0]);
        write("status.txt", "code=1 state=starting in_s=3\n");
        runSide();
        assert(!strcmp(bmw::model_texts[first], "Starting"));
        const unsigned more = runLooks();
        assert(more && more < 60);
    }
    // Layout: one entry is always ticked, No gear at first
    typedef hud_page::OptionIds Ids;
    bmw::shown(Ids::layout);
    runSide();
    assert(gearTicked() == 'N' && access("gear", F_OK) != 0);
    static const struct { unsigned action; char name; } gears[] = {
        {Ids::gear_a, 'A'}, {Ids::gear_b, 'B'}, {Ids::gear_c, 'C'}, {Ids::gear_d, 'D'}};
    char design[4];
    for (unsigned i = 0; i < 4; ++i)             // each takes the last one's place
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
    bmw::shown(Ids::layout); runSide();
    assert(gearTicked() == 'N');
    // Display options > D, S or M with the gear: off at first, a file, and its process is started when it is ticked, not when unticked
    bmw::model_bools[Ids::lever_tick] = 1;
    bmw::shown(Ids::display); runSide();
    assert(bmw::model_bools[Ids::lever_tick] == 0 && access("lever", F_OK) != 0);
    HudScreen::leverStart() = countStart;
    bmw::pressAction(Ids::lever); runSide();
    assert(bmw::model_bools[Ids::lever_tick] == 1 && access("lever", F_OK) == 0 && leverStarts == 1);
    bmw::shown(Ids::display); runSide();
    assert(bmw::model_bools[Ids::lever_tick] == 1 && leverStarts == 1 && gearTicked() == 'N');
    bmw::pressAction(Ids::lever); runSide();
    assert(bmw::model_bools[Ids::lever_tick] == 0 && access("lever", F_OK) != 0 && leverStarts == 1);
    // Display options > Max rpm: always one ticked, 6000 without a choice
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
    // Diagnostics: the bar's checkbox is a file, unticked at first
    bmw::shown(Ids::diagnostics);
    runSide();
    assert(bmw::model_bools[Ids::bar_ack_tick] == 0 && access("bar-ack", F_OK) != 0);
    assert(!strcmp(bmw::model_texts[Ids::confirm_line], HudScreen::confirmLines(hud::kConfirmOff)[0]));
    assert(strstr(bmw::model_texts[Ids::confirm_line + 1], "does not move"));
    for (int confirm = 0; confirm < 3; ++confirm) for (unsigned i = 0; i < unsigned(Ids::confirm_lines); ++i)
        assert(HudScreen::confirmLines(confirm)[i][0] && strlen(HudScreen::confirmLines(confirm)[i]) <= 46);
    bmw::pressAction(Ids::bar_ack);
    runSide();
    assert(bmw::model_bools[Ids::bar_ack_tick] == 1 && access("bar-ack", F_OK) == 0);
    bmw::shown(Ids::diagnostics);                     // left and opened again: still ticked
    runSide();
    assert(bmw::model_bools[Ids::bar_ack_tick] == 1);
    bmw::pressAction(Ids::bar_ack);
    runSide();
    assert(bmw::model_bools[Ids::bar_ack_tick] == 0 && access("bar-ack", F_OK) != 0);
    // the service changed over by itself: ticked with Diagnostics still open, and pressing it changes nothing
    write("status.txt", "code=3 confirm=0 state=drawing why=drawing up_s=50\n");
    bmw::shown(Ids::diagnostics); runSide();
    assert(bmw::model_bools[Ids::bar_ack_tick] == 0);
    write("status.txt", "code=3 confirm=2 state=drawing why=drawing up_s=52\n");
    runSide();                                   // the look that comes by itself
    assert(bmw::model_bools[Ids::bar_ack_tick] == 1 && access("bar-ack", F_OK) != 0);
    assert(strstr(bmw::model_texts[Ids::confirm_line], "On by itself"));
    bmw::pressAction(Ids::bar_ack); runSide();
    assert(bmw::model_bools[Ids::bar_ack_tick] == 1 && access("bar-ack", F_OK) != 0);
    write("status.txt", "code=3 confirm=0 state=drawing why=drawing up_s=1\n");   // the next start: open again
    bmw::shown(Ids::diagnostics); runSide();
    assert(bmw::model_bools[Ids::bar_ack_tick] == 0);
    bmw::pressAction(Ids::bar_ack); runSide();
    assert(strstr(bmw::model_texts[Ids::confirm_line], "as chosen") && access("bar-ack", F_OK) == 0);
    bmw::pressAction(Ids::bar_ack); runSide();
    assert(access("bar-ack", F_OK) != 0);
    const unsigned left = runLooks();            // the looks end by themselves, a minute after the last press
    assert(left && left <= 60);
    // a service that stopped, or whose line stands still, needs nothing: the choice is the user's again
    write("status.txt", "code=10 confirm=2 cluster=1 asked=2 hud=1 state=stopped up_s=60\n");
    bmw::shown(Ids::diagnostics); runSide();
    assert(bmw::model_bools[Ids::bar_ack_tick] == 0 && !strcmp(bmw::model_texts[Ids::cluster_line], "Stopped"));
    runLooks();                                  // its last line stands still and stays readable
    assert(!strcmp(bmw::model_texts[Ids::cluster_line], "Stopped") && !bmw::model_texts[Ids::cluster_line + 1][0]);
    static const char* const unreadable[] = {"", "nonsense confirm=2 cluster=1 asked=2 hud=1\n"};
    for (unsigned i = 0; i < 2; ++i) {
        write("status.txt", unreadable[i]);
        bmw::shown(Ids::diagnostics); runSide();
        assert(bmw::model_bools[Ids::bar_ack_tick] == 0 && strstr(bmw::model_texts[Ids::cluster_line], "not running"));
    }
    runLooks();
    bmw::pressAction(Ids::bar_ack); runSide();   // a press alone starts the looks again
    assert(bmw::model_bools[Ids::bar_ack_tick] == 1 && runLooks() > 40);
    bmw::pressAction(Ids::bar_ack); runSide();
    assert(access("bar-ack", F_OK) != 0);
    runLooks();
    // the cluster's lines come with it, from the same look
    write("status.txt", "code=3 confirm=2 cluster=1 asked=2 hud=1 state=drawing up_s=62\n");
    bmw::shown(Ids::diagnostics); runSide();
    assert(bmw::model_bools[Ids::bar_ack_tick] == 1 && !strcmp(bmw::model_texts[Ids::cluster_line], "Cluster: 6WA-full"));
    runLooks();
    assert(bmw::model_bools[Ids::bar_ack_tick] == 0 && strstr(bmw::model_texts[Ids::cluster_line], "not running"));
    bmw::shown(Ids::diagnostics); runSide();     // opened again: the line that stood still is not believed anew
    assert(bmw::model_bools[Ids::bar_ack_tick] == 0 && strstr(bmw::model_texts[Ids::cluster_line], "not running"));
    runLooks();
    // Diagnostics > Area test: three checkboxes, each a file of its own
    bmw::shown(Ids::areas); runSide();
    assert(strstr(bmw::model_texts[Ids::area_line], "Parked") && strlen(bmw::model_texts[Ids::area_line + 1]) <= 46);
    static const char* const areas[] = {"area1", "area2", "area3"};
    for (unsigned i = 0; i < 3; ++i) {
        assert(bmw::model_bools[Ids::area_tick + i] == 0 && access(areas[i], F_OK) != 0);
        bmw::pressAction(Ids::area_pick + i); runSide();
        assert(bmw::model_bools[Ids::area_tick + i] == 1 && access(areas[i], F_OK) == 0);
    }
    bmw::pressAction(Ids::area_pick + 1); runSide();
    assert(access("area1", F_OK) == 0 && access("area2", F_OK) != 0 && access("area3", F_OK) == 0);
    assert(bmw::model_bools[Ids::area_tick] == 1 && bmw::model_bools[Ids::area_tick + 1] == 0);
    // Diagnostics > Navigation log: one checkbox
    bmw::shown(Ids::nav); runSide();
    assert(bmw::model_bools[Ids::nav_tick] == 0 && strstr(bmw::model_texts[Ids::nav_line], "Only listens"));
    bmw::pressAction(Ids::nav_pick); runSide();
    assert(bmw::model_bools[Ids::nav_tick] == 1 && access("nav", F_OK) == 0 && access("area2", F_OK) != 0);
    bmw::pressAction(Ids::nav_pick); runSide();
    assert(bmw::model_bools[Ids::nav_tick] == 0 && access("nav", F_OK) != 0);
    assert(access("draw", F_OK) == 0);           // the HUD rpm switch is another file
    page.close();
    printf("hud page life cycle passed; the screen is %u bytes, the page %u\n", unsigned(sizeof(HudScreen)),
           unsigned(sizeof(Page)));
    return 0;
}
