// SPDX-License-Identifier: GPL-3.0-only
// NBT Dash's page inside the platform's whole page life on a PC (platform/wrapper-page/test_hmi_host.hpp stands in for
// iDrive): created through the plugin entry, focus, the 150 ms tick, CDS deliveries, the reader's records, the
// toolbar button, leaving and coming back. Checks the models iDrive gets, the want file the reader gets and that
// the reader is started with the F10's back-off.
#define NBTDASH_RECORD_CAR "car.rec"
#define NBTDASH_RECORD_VALUES "values.rec"
#define NBTDASH_RECORD_FAULTS "faults.rec"
#define NBTDASH_PROFILES "profiles"
#define NBTDASH_LOCK "reader.lock"
#define NBTDASH_OPTIONS_HOME "."
#define NBTDASH_OPTIONS_RAM "test-dash"
#include "platform/wrapper-page/test_hmi_host.hpp"
#include <string>
#include <atomic>
#include <signal.h>
#include <unistd.h>
namespace page_runtime {
static uint64_t simulated_ms = 1000;
static uint64_t testTime() { return simulated_ms; }
}
#define now_ms testTime
#include "platform/wrapper-page/page.cpp"
#include "platform/wrapper-page/visit.cpp"
#include "platform/wrapper-page/subscriptions.cpp"
#include "platform/wrapper-page/tick.cpp"
#include "apps/nbt-dash/page/dash.hpp"
#undef now_ms

TEST_WRAPPER_FILES("dash.so", "DASH");
using namespace wrapper_page;
using page_runtime::simulated_ms;
using bmw::properties;
using dash_page::Plan;

// the fault list's own work (apps/nbt-dash/page/fault_screen.hpp), apart from the page's ticks
static std::atomic<bmw::Runnable*> side(0);
static void sidePost(bmw::PluginApp&, bmw::Runnable* task) { assert(!side.exchange(task)); }

// OPTION > Settings: its work on the dispatcher, and nbt_reset's starts counted, never run
static unsigned resets;
static pid_t fakeSpawn(const char*, const char*) { ++resets; return 99; }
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

static std::string slurp(const char* path) {
    char buf[256] = {};
    FILE* f = fopen(path, "r");
    if (!f) return "";
    const size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    return std::string(buf, n);
}

static void send(const char* property, const char* text) {
    unsigned short payload[180] = {};
    for (unsigned j = 0; text[j]; ++j) payload[j] = (unsigned char)text[j];
    for (unsigned i = 0; i < bmw::subscriptions; ++i)
        if (!strcmp(properties[i].name, property)) {
            bmw::CdsDelegate handler = properties[i].handler;
            assert(handler.function(handler.object, bmw::BasicString<unsigned short>(payload)));
            return;
        }
    assert(!"no such subscription");
}

static void tick(unsigned count = 1) {
    for (unsigned i = 0; i < count; ++i) {
        simulated_ms += 150;
        bmw::dispatch();
    }
}

// a long stretch of the page's time: a tick takes 150 ms of real time too, so these go 900 ms at once
static void pass(unsigned seconds) {
    for (unsigned ms = 0; ms < seconds * 1000; ms += 900) {
        simulated_ms += 900;
        bmw::dispatch();
    }
}

// a process that holds the reader's lock, as a running reader does; started before the page has threads
static pid_t lockHolder() {
    int ready[2];
    assert(!pipe(ready));
    const pid_t pid = fork();
    assert(pid >= 0);
    if (!pid) {
        alarm(300);                               // never left behind, whatever becomes of the test
        dash::ReaderLock lock;
        const char ok = lock.take(NBTDASH_LOCK) ? 1 : 0;
        if (write(ready[1], &ok, 1) == 1) for (;;) pause();
        _exit(1);
    }
    char ok = 0;
    assert(read(ready[0], &ok, 1) == 1 && ok);
    close(ready[0]);
    close(ready[1]);
    return pid;
}

// what a model shows: the last picture the page sent, or the one the description installs (the page sends only changes)
static unsigned model(unsigned m) {
    if (bmw::models[m]) return bmw::models[m];
    unsigned installed[Plan::models];
    dash_page::Board::blank(installed);
    return installed[m - Plan::first];
}

int main() {
    char dir[] = "/tmp/nbtdash-page-XXXXXX";
    assert(mkdtemp(dir));
    const std::string profiles = std::string("cp -r ") + getenv("PWD") + "/profiles " + dir + "/profiles";
    assert(!system(profiles.c_str()) && !chdir(dir));
    library("dash");
    wrapper_page::reader_pid = lockHolder();
    write("armed", "1\n");
    bmw::expected = 6;
    bmw::IDispatcher dispatcher;
    bmw::Bundle bundle;
    // the startup guard lets an armed install start, as the plugin's entry asks it
    assert(wrapper_page::allow());
    dash_page::FaultScreen::poster() = &sidePost;
    page_runtime::OptionPages::poster() = &sidePost;
    dash_page::Options::spawner() = &fakeSpawn;
    Dash dash;
    Page page(dispatcher, "test", bundle, bundle, dash);
    assert(page.start());
    // a clock that failed, or stands before the page's start, proves nothing
    assert(!proofAge(0, 1000) && !proofAge(999, 1000) && proofAge(1500, 1000) == 500);
    simulated_ms = 4100;
    bmw::setFocus(true);
    // the first display: its mark is on the flash once something is drawn. Leaving does not wait for the flash; the
    // dispatcher takes the mark away
    tick();
    assert(access("active", F_OK) == 0);
    bmw::setFocus(false);
    assert(access("active", F_OK) == 0);
    tick();
    assert(access("active", F_OK) != 0 && access("displayed", F_OK) != 0);
    bmw::setFocus(true);
    tick(4);
    // the ignition guard: no engine speed from iDrive yet, so no reader and no want file, and the page says why
    assert(model(Plan::dial) == unsigned(Plan::sign_engine_off));
    assert(wrapper_page::readers == 0 && access(files.want, F_OK) != 0);
    send("engine.RPMSpeed", "{\"RPMSpeed\":0}");                // ignition on, engine off: still nothing
    tick(4);
    assert(wrapper_page::readers == 0 && access(files.want, F_OK) != 0);
    send("engine.RPMSpeed", "{\"RPMSpeed\":780}");              // the engine runs
    tick(4);
    // the first 2 s of a visit: nothing asked yet, and the page says it is loading
    assert(model(Plan::dial) == unsigned(Plan::sign_wait));
    assert(wrapper_page::readers == 0 && access(files.want, F_OK) != 0);
    tick(6);
    // before the car is known: the waiting dial, CDS tiles, the reader started once and asked for values
    assert(model(Plan::dial) == unsigned(Plan::sign_wait));
    assert(wrapper_page::readers == 1);
    const std::string want = slurp(files.want);
    assert(want.compare(0, 3, "W1 ") == 0 && want.find(" 65535 0\n") != std::string::npos);
    send("engine.temperature", "{\"temperature\":{\"engine\":88,\"oil\":102}}");
    tick();
    // the page was left and entered again above: the first value may arrive before the feed is asked for again
    send("engine.temperature", "{\"temperature\":{\"engine\":88,\"oil\":102}}");
    tick();
    assert(model(Plan::tiles_first + 2) == dash_page::pairImage(Plan::pair, 0, '8', '8'));
    assert(model(Plan::tiles_first + 3) == dash_page::pairImage(Plan::pair, 0, ' ', ' '));
    assert(bmw::visible.at[dash_page::OptionIds::dpf_button] == -1);   // the car is not known: no DPF button yet
    // the reader's records arrive
    write("car.rec", "I1 12 known 0F1EF0 D73N57E0 engine-dde7-n57.cfg\nI1 18 known 0F14B8 GKEB23TU gearbox-zf8hp.cfg\n");
    write("values.rec", "V1 5000 0 26420 0 11180 0 22010 0 350 0 950 0 184 0 120 0 3120 0 4120 -1 0 -1 0 -1 0 -1 0 0 0 0 860\n");
    tick(3);
    assert(model(Plan::dial) == unsigned(Plan::level) + 18);
    assert(model(Plan::big + 1) == dash_page::pairImage(Plan::big_pair, 0, '8', ' '));
    // a diesel: its DPF button appears, once, from the dispatcher; it opens the DPF screen, the first button leaves it
    runSide();
    assert(bmw::visible.at[dash_page::OptionIds::dpf_button] == 1);
    bmw::pressAction(23);
    tick(3);
    assert(!side.load() && dash.model().screen() == dash_page::Model::kDpf);
    assert(model(Plan::big) == dash_page::pairImage(Plan::big_pair, 0, '1', '8'));
    assert(model(Plan::status) == unsigned(Plan::regen));     // no regeneration
    bmw::pressAction(21);
    tick(3);
    assert(dash.model().screen() == dash_page::Model::kEngine);
    // the fault code button: the fault screen, a new scan, no values asked for until it is in
    bmw::pressAction(22);
    tick(3);
    assert(model(Plan::dial) == unsigned(Plan::sign_scanning));
    assert(model(Plan::fault_headers) == unsigned(Plan::header) + 3);
    assert(slurp(files.want).find(" 0 1\n") != std::string::npos);
    write("faults.rec", "F1 1 9000 2\nU 12 read 00 0 1\nD 4A1B2C 09\nU 18 read 00 0 0\n");
    tick(3);
    assert(model(Plan::fault_headers) == unsigned(Plan::header) + 11);
    assert(model(Plan::fault_headers + 1) == unsigned(Plan::header) + 10);
    // the same scan is not read again, whatever follows its first line; another scan's time is
    write("faults.rec", "F1 1 9000 2\nU 12 read 00 0 0\nU 18 read 00 0 0\n");
    tick(3);
    assert(model(Plan::fault_headers) == unsigned(Plan::header) + 11);
    write("faults.rec", "F1 1 9001 2\nU 12 read 00 0 0\nU 18 read 00 0 0\n");
    tick(3);
    assert(model(Plan::fault_headers) == unsigned(Plan::header) + 10);
    write("faults.rec", "F1 1 9002 2\nU 12 read 00 0 1\nD 4A1B2C 09\nU 18 read 00 0 0\n");
    tick(3);
    assert(model(Plan::fault_headers) == unsigned(Plan::header) + 11);
    assert(model(Plan::fault_units) == unsigned(Plan::unit) && model(Plan::fault_units + 1) == unsigned(Plan::unit) + 1);
    char resumed[32];                             // the scan is in: the values are read on, on this screen too
    snprintf(resumed, sizeof resumed, " %u 1\n", dash.model().readMask());
    assert(dash.model().readMask() && slurp(files.want).find(resumed) != std::string::npos);
    assert(model(Plan::tiles_first + 3) == unsigned(Plan::hexpair) + 0x2C && model(Plan::tiles_first + 1) == unsigned(Plan::code));
    assert(model(Plan::tiles_first) == unsigned(Plan::ring_blank));
    // with the scan in, the same button also opens the text fault list (its work runs on the dispatcher)
    assert(dash.list().attached() && dash.list().opened() == 0);
    bmw::pressAction(22);
    for (unsigned i = 0; i < 200 && !side.load(); ++i) usleep(10000);
    bmw::Runnable* show = side.exchange(0);
    assert(show);
    show->run();
    assert(dash.list().opened() == 1);
    // iDrive shows the list: the heading and one row per unit and code; a pressed row fills the detail
    const unsigned tables = bmw::table_updates;
    assert(bmw::list_focus.function(bmw::list_focus.object, bmw::Parcel(true)));
    for (unsigned i = 0; i < 200 && !side.load(); ++i) usleep(10000);
    bmw::Runnable* fill = side.exchange(0);
    assert(fill);
    fill->run();
    assert(bmw::table_updates == tables + 1 && strstr(bmw::heading_text, "1 fault code.") != 0);
    assert(!bmw::table_cells[0].impl && !bmw::table_cells[2].impl);   // the table freed its cells once iDrive had them
    assert(bmw::row_press.function(bmw::row_press.object, bmw::Parcel(true)));       // row 1
    for (unsigned i = 0; i < 200 && !side.load(); ++i) usleep(10000);
    bmw::Runnable* detail = side.exchange(0);
    assert(detail);
    detail->run();
    assert(bmw::table_updates == tables + 2);
    bmw::pressAction(21);
    tick(2);
    assert(model(Plan::dial) == unsigned(Plan::level) + 18 && model(Plan::status) == unsigned(Plan::faultsum) + 2);
    // the reader is gone (the stub says so): started again after 6.5 s, three times quickly, then every 30 s
    const unsigned before = wrapper_page::readers;
    tick(10);                                     // 1.5 s: too soon
    assert(wrapper_page::readers == before);
    tick(40);                                     // past 6.5 s
    assert(wrapper_page::readers == before + 1);
    pass(60);                                     // two more quick starts, then the slow ones
    assert(wrapper_page::readers <= before + 5);
    // leaving the page deletes the want file, so the reader leaves within 10 s
    bmw::setFocus(false);
    assert(access(files.want, F_OK) != 0);
    // coming back: the Engine screen, the car read again, the scan number keeps counting
    bmw::setFocus(true);
    tick(4);
    assert(dash.model().screen() == dash_page::Model::kEngine && dash.model().carKnown());
    assert(dash.model().scanWanted() == 1);
    assert(access(files.want, F_OK) != 0);        // no reader is running: the first 2 s nothing is asked
    // back while our own reader still runs: it is asked at once, and no other is started
    bmw::setFocus(false);
    wrapper_page::reader_alive = true;
    const unsigned kept = wrapper_page::readers;
    bmw::setFocus(true);
    tick(2);
    assert(access(files.want, F_OK) == 0 && wrapper_page::readers == kept);
    assert(model(Plan::dial) == unsigned(Plan::sign_wait));      // until it has read something in this visit
    wrapper_page::reader_alive = false;
    // OPTION > Settings > Screens: every box ticked, then boost and the DPF button switched off
    typedef dash_page::OptionIds O;
    bmw::shown(O::dashboard);
    runSide();
    for (unsigned i = 0; i < unsigned(dash_page::Model::kChoices); ++i) assert(bmw::model_bools[O::choice_tick + i] == 1);
    bmw::pressAction(O::choice_action + dash_page::kBoost);
    runSide();
    assert(bmw::model_bools[O::choice_tick + dash_page::kBoost] == 0 && slurp("settings") == "S1 8\n");
    bmw::pressAction(O::choice_action + dash_page::kTileKeys);
    bmw::pressAction(O::choice_action + dash_page::kCabin);
    bmw::pressAction(O::choice_action + dash_page::kCabin);      // twice: back on
    runSide();
    assert(slurp("settings") == "S1 1008\n" && bmw::model_bools[O::choice_tick + dash_page::kCabin] == 1);
    // back on the page: no DPF button, no boost, and neither is read
    bmw::setFocus(false);
    bmw::setFocus(true);
    tick(4);
    assert(dash.model().hidden() == 0x1008u && !dash.model().dpfScreen());
    runSide();
    assert(bmw::visible.at[O::dpf_button] == 0);
    // the car is known from before, but nothing was read in this visit: still the loading screen, also while the
    // reader cannot start (another app holds the lock); then a reading comes
    assert(model(Plan::dial) == unsigned(Plan::sign_wait) && access(files.want, F_OK) != 0);
    tick(60);
    assert(model(Plan::dial) == unsigned(Plan::sign_wait) && access(files.want, F_OK) == 0);
    char fresh[200];
    snprintf(fresh, sizeof fresh, "V1 %llu 0 26420 0 11180 0 22010 0 350 0 950 0 184 0 120 0 3120 0 4120 -1 0 -1 0 -1 0 -1 0 0 0 0 860\n",
             (unsigned long long)simulated_ms);
    write("values.rec", fresh);
    tick(3);
    assert(model(Plan::dial) == unsigned(Plan::level));          // this visit has no coolant from iDrive yet: an empty dial
    for (unsigned t = 0; t < unsigned(Plan::tiles); ++t) {
        const unsigned caption = model(Plan::tiles_first + 4 * t + 1);
        assert(caption != unsigned(Plan::caption) + 2 * dash_page::kBoost && caption != unsigned(Plan::caption) + 2 * dash_page::kBoost + 1);
    }
    const unsigned mask = dash.model().readMask();
    char shownMask[32];
    snprintf(shownMask, sizeof shownMask, " %u 0\n", mask);
    assert(slurp(files.want).find(shownMask) != std::string::npos && mask && mask != (1u << 15) - 1);
    // About: the version, who built it, the engine and gearbox found
    write("version", "0.9.0\n");
    write("test-dash-car", "I1 12 known 0F1EF0 D73N57E0 engine-dde7-n57.cfg\nI1 18 known 0F14B8 GKEB23TU gearbox-zf8hp.cfg\n");
    bmw::shown(O::about);
    runSide();
    assert(!strncmp(bmw::model_texts[O::about_line], "NBT Dash", 8) && !strcmp(bmw::model_texts[O::about_line + 1], "Version 0.9.0"));
    assert(!strcmp(bmw::model_texts[O::about_line + 2], page_runtime::kAuthor));
    assert(strstr(bmw::model_texts[O::about_line + 3], "D73N57E0") && strstr(bmw::model_texts[O::about_line + 4], "GKEB23TU"));
    assert(strstr(bmw::model_texts[O::about_line + 5], "Credits"));
    // Developer: the reader's state; Reboot asks first, then starts nbt_reset once
    bmw::shown(O::developer);
    runSide();
    assert(!strncmp(bmw::model_texts[O::developer_line], "Reader running", 14));
    bmw::shown(O::reboot_ask);
    runSide();
    assert(strstr(bmw::model_texts[O::reboot_line], "Reboot") && resets == 0);
    bmw::shown(O::rebooting);
    runSide();
    bmw::shown(O::rebooting);
    runSide();
    assert(resets == 1 && !strncmp(bmw::model_texts[O::rebooting_line], "Rebooting", 9));
    // the reader's page, a settings reset, and Switch off from the next start
    const unsigned lists = bmw::table_updates;
    bmw::shown(O::reader);
    runSide();
    assert(bmw::table_updates == lists + 1);
    bmw::pressAction(O::reset);
    runSide();
    assert(slurp("settings") == "S1 0\n" && strstr(bmw::model_texts[O::developer_line], "Settings reset"));
    bmw::pressAction(O::off_yes);
    runSide();
    assert(slurp("disabled").find("switched off in iDrive") == 0);
    assert(strstr(bmw::model_texts[O::off_done_line], "off from the next start"));
    // the engine stopped more than 2 minutes ago: the want file goes, so the reader leaves, and none is started
    bmw::setFocus(false);
    bmw::setFocus(true);
    send("engine.RPMSpeed", "{\"RPMSpeed\":0}");
    tick(4);
    runSide();                                    // the settings were reset: the DPF button is back
    assert(bmw::visible.at[O::dpf_button] == 1);
    pass(135);                                    // 135 s since the last running sample
    assert(model(Plan::dial) == unsigned(Plan::sign_engine_off) && access(files.want, F_OK) != 0);
    const unsigned started = wrapper_page::readers;
    pass(60);                                     // a minute more: no reader is started
    assert(access(files.want, F_OK) != 0 && wrapper_page::readers == started);
    // and it runs again: asked for values once more
    // (the first event after a timed-out GET only settles that GET, as the platform's Poll says, so two come)
    send("engine.RPMSpeed", "{\"RPMSpeed\":820}");
    send("engine.RPMSpeed", "{\"RPMSpeed\":830}");
    tick(4);
    assert(model(Plan::dial) != unsigned(Plan::sign_engine_off) && access(files.want, F_OK) == 0);
    // a car that never answers: after six starts the reader is given up on, and the page stops waiting: iDrive's values
    bmw::setFocus(false);
    assert(!unlink("car.rec"));
    const unsigned tried = wrapper_page::readers;
    bmw::setFocus(true);
    tick(4);
    assert(model(Plan::dial) == unsigned(Plan::sign_wait));
    for (unsigned i = 0; i < 5; ++i) {
        pass(30);
        for (unsigned k = 0; k < 2; ++k) {
            send("engine.RPMSpeed", "{\"RPMSpeed\":800}");
            send("engine.temperature", "{\"temperature\":{\"engine\":88,\"oil\":102}}");
        }
    }
    tick(2);
    assert(wrapper_page::readers == tried + 6 && !dash.model().carKnown());
    assert(model(Plan::dial) == unsigned(Plan::level) + 18);
    assert(model(Plan::tiles_first + 1) == unsigned(Plan::caption) + 2 * dash_page::kEngineOil);
    // only the oil temperature arrives: the property is not asked for again while it does
    unsigned temperature = 0;
    while (strcmp(properties[temperature].name, "engine.temperature")) ++temperature;
    for (unsigned i = 0; i < 2; ++i) send("engine.temperature", "{\"temperature\":{\"engine\":null,\"oil\":102}}");
    tick();
    const unsigned gets = properties[temperature].gets;
    for (unsigned i = 0; i < 6; ++i) {
        simulated_ms += 900;
        send("engine.temperature", "{\"temperature\":{\"engine\":null,\"oil\":102}}");
        bmw::dispatch();
    }
    assert(properties[temperature].gets == gets);
    kill(wrapper_page::reader_pid, SIGKILL);
    page.close();
    printf("page life cycle passed; the screen is %u bytes, the page %u\n", unsigned(sizeof(Dash)), unsigned(sizeof(Page)));
    return 0;
}
