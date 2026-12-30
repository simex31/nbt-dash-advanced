// SPDX-License-Identifier: GPL-3.0-only
// The controller: NBT Dash as a screen of the wrapper page platform (platform/wrapper-page, from myNBT-iD4-Apps by way
// of the F10 dashboard). The platform owns the page's life (startup guard, focus, the 150 ms tick, CDS
// subscriptions, drawing only changed models); this class turns CDS texts and the reader's records into the Model,
// asks the reader for what the visible screen needs, and has the Board pick the pictures.
//
// Resource rules (the page runs inside iDrive's process for as long as the car is on):
//   - no heap: the Model, the Board and every buffer are members or on the stack, all of fixed size
//   - each record is opened, read (at most 32 KB) and closed in one go, at most every 300 ms, and only while the page
//     is shown; the car record every 2 s until it is known, the fault record whole only when its first line names
//     another scan
//   - the reader is started again when it is gone, three times quickly (6.5 s), then every 30 s; after six starts in
//     a row that never ran a minute it is left off until the next visit (the platform's own limit is six per visit): each start registers a new MOST client, so a car whose tunnel never comes
//     up does not get one every 30 s for a whole drive. The page log gets one line per start and per exit
//   - nothing is asked in the first 2 s of a visit: paging past the app starts no reader, and the reader of the app
//     left just before gets time to go (it keeps the shared lock about 10 s after its page closed). This app's own
//     reader, still running from the last visit (back from the fault list or the settings), is asked at once
//   - "Reading the car..." stays up until the first reading of this visit is in, also while another app holds the
//     lock. It gives way to the dashboard with "--" when the reader has run 20 s without a reading, when it is given
//     up on (iDrive's own values only, if the car is not known), or when nothing on the dashboard needs it
//   - "running" means the process exists and holds the shared reader lock (or was started moments ago): with
//     SPAWN_NOZOMBIE its process id is free again at once, and another process could have it
//   - three toolbar buttons, a screen each: Engine, fault codes and DPF. The DPF button is there only on a diesel and
//     while it is ticked in the settings; it is switched on the page's dispatcher (options.hpp), as the car is known
//   - the scan id goes to the reader only while the fault screen is open (0 on the others). The values rest only until
//     the scan is in: read on after it, they are not "--" on the next screen, and a regeneration is still followed
//   - once a scan is in, the fault code button pressed again also opens the fault list in iDrive's own text
//     screens, with the descriptions (fault_screen.hpp); Back from there returns to the Engine screen. The page of
//     codes turns too, so the button still works if the list does not open
//   - OPTION > Settings (options.hpp): the values switched off there are read again at each visit; the reader is asked
//     only for what the dashboard shows
//   - the want file is replaced whole each tick while shown; the platform deletes it when the page is left, and the
//     reader leaves 10 s later
//   - the ignition guard: nothing goes to the car's control units unless iDrive's own engine speed (CDS
//     engine.RPMSpeed) showed the engine running in the last 2 minutes. Until then the want file is removed and no
//     reader is started, and the page says "Start the engine to read the car" with iDrive's own values only. The
//     2 minutes cover an auto start/stop at the lights and a look at the fault list right after the engine is
//     switched off. Why: after the SSH unlock and the installs an F15 logged a fault storm (2026-12-27); the apps
//     were not found to cause it, but a car that is not running should get no diagnostic traffic from this app
#ifndef APPS_NBT_DASH_PAGE_DASH_HPP
#define APPS_NBT_DASH_PAGE_DASH_HPP

#include "apps/nbt-dash/page/board.hpp"
#include "apps/nbt-dash/page/fault_screen.hpp"
#include "apps/nbt-dash/page/options.hpp"
#include "apps/nbt-dash/ram_files.h"
#include "platform/wrapper-page/cds.hpp"
#include "platform/wrapper-page/launch.hpp"
#include "platform/wrapper-page/screen.hpp"
#include "platform/wrapper-page/session.hpp"
#include "platform/wrapper-page/value.hpp"
#include "core/lock.hpp"

#ifndef NBTDASH_RECORD_CAR
#define NBTDASH_RECORD_CAR RAM3_NBTDASH_CAR
#define NBTDASH_RECORD_VALUES RAM3_NBTDASH_VALUES
#define NBTDASH_RECORD_FAULTS RAM3_NBTDASH_FAULTS
#define NBTDASH_PROFILES NBTDASH_HOME
#define NBTDASH_LOCK NBT_DASH_SHARED_LOCK
#endif

namespace wrapper_page {

class Dash : public Screen {
public:
    Dash() : list_(NBTDASH_RECORD_FAULTS), reader_(0), starts_(0), launches_(0), was_running_(false), gave_up_(false),
             waiting_(false), loaded_(false), visit_ms_(0), asked_ms_(0), read_ms_(0), car_ms_(0), engine_ms_(0) {}

    unsigned first() const { return dash_page::Plan::first; }
    unsigned count() const { return dash_page::Plan::models; }
    unsigned readings() const { return 0; }   // no DME reader of the platform: this app has its own

    const Feed* feed(unsigned i) const {
        static const Feed specs[] = {
            {"engine.temperature", 1000, 2000, true}, {"sensors.temperatureExterior", 5000, 10000, true},
            {"sensors.temperatureInterior", 2000, 5000, true}, {"sensors.battery", 30000, 30000, true},
            {"sensors.fuel", 5000, 10000, true},
            {"engine.RPMSpeed", 500, 1000, true}
        };
        return i < sizeof specs / sizeof specs[0] ? specs + i : 0;
    }

    // a new visit: the Engine screen first and every value from scratch (the records are read again at once); the scan
    // number keeps counting, so a reader still running from the last visit scans again when the fault screen opens
    void enter() {
        model_.newVisit();
        model_.hide(options_.hidden());   // OPTION > Settings > Screens, as chosen before this visit
        car_ms_ = 0;
        starts_ = launches_ = 0;
        was_running_ = gave_up_ = loaded_ = false;
        visit_ms_ = 0;
        read_ms_ = 0;   // asked_ms_ stays: a reader from the last visit may still run
    }

    // the toolbar buttons, in the order of Model::Screen
    unsigned buttons() const { return 3; }
    void pressed(unsigned button) {
        const dash_page::Model::Screen screen = button == 1 ? dash_page::Model::kFaults :
                                                button == 2 ? dash_page::Model::kDpf : dash_page::Model::kEngine;
        if (screen == dash_page::Model::kFaults && model_.screen() == screen && model_.scanned() && list_.attached())
            list_.open();
        model_.press(screen);
    }

    void attach(bmw::PluginApp& page) { list_.attach(page); options_.attach(page); }
    void detach() { list_.close(); options_.close(); }
    dash_page::Options& options() { return options_; }
    const dash_page::FaultScreen& list() const { return list_; }

    void deliver(unsigned i, const char* text, uint64_t ms) {
        if (!text || !ms) return;
        int64_t n;
        switch (i) {
        case 0: {
            Sample t[5] = {};
            if (cds::accept(coolant, text, t, ms)) {
                if (t[coolant].stamp) model_.cds(dash_page::kCoolant, t[coolant].value * 10);
                if (t[oil].stamp) model_.cds(dash_page::kEngineOil, t[oil].value * 10);
            }
            break;
        }
        case 1:
            if (cds::thousandths(text, "temperatureExterior", 0, n) && n >= -60000 && n <= 90000)
                model_.cds(dash_page::kOutside, tenths(n));
            break;
        case 2:
            if (cds::thousandths(text, "temperatureInterior", 0, n) && n >= -60000 && n <= 90000)
                model_.cds(dash_page::kCabin, tenths(n));
            break;
        case 3:
            if (cds::thousandths(text, "battery", 0, n) && n >= 0 && n <= 100000) model_.cds(dash_page::kBattery, tenths(n));
            break;
        case 4:
            if (cds::thousandths(text, "fuel", "range", n) && n >= 0 && n <= 5000000) model_.cds(dash_page::kRange, tenths(n));
            break;
        case 5: {   // {"RPMSpeed":780}: only a running engine opens the guard
            Sample t[5] = {};
            if (cds::accept(rpm, text, t, ms) && t[rpm].stamp && t[rpm].value >= int(running_rpm)) engine_ms_ = ms;
            break;
        }
        }
    }

    // every tick while shown
    void expire(uint64_t now_ms) {
        if (!visit_ms_) visit_ms_ = now_ms;
        model_.clock(now_ms);
        ask(now_ms);
        collect(now_ms);
        if (model_.carKnown()) options_.dpfButton(model_.dpfScreen());   // until then as it was
        model_.load(loading(now_ms), gave_up_);
    }

    void select(const WrapperData&, unsigned* ids) { dash_page::Board::draw(model_, ids); }
    void blank(unsigned* ids) { dash_page::Board::blank(ids); }

    const dash_page::Model& model() const { return model_; }

private:
    enum { retry_ms = 6500, slow_retry_ms = 30000, fast_starts = 3, max_starts = 6, good_run_ms = 60000,
           read_every_ms = 300, car_every_ms = 2000, lock_grace_ms = 3000, running_rpm = 400, engine_grace_ms = 120000,
           settle_ms = 2000, no_reading_ms = 20000 };
    dash_page::Model model_;
    dash_page::FaultScreen list_;
    dash_page::Options options_;
    char record_[dash_page::kRecordMax];   // a member, not the stack: a fault record with descriptions can be 28 KB
    pid_t reader_;
    unsigned starts_, launches_;
    bool was_running_, gave_up_, waiting_;
    bool loaded_;          // this visit has had a reading, or none is to be expected
    uint64_t visit_ms_;    // the first tick of this visit, 0: not yet
    uint64_t asked_ms_, read_ms_, car_ms_;
    uint64_t engine_ms_;   // the last CDS sample with the engine running (page clock), 0: none yet

    static int tenths(int64_t thousandths) {
        return int(thousandths >= 0 ? (thousandths + 50) / 100 : -((-thousandths + 50) / 100));
    }

    // the reader process is ours only while it holds the shared lock; right after the start it may not have it yet
    bool running(uint64_t now_ms) const {
        if (!alive(reader_)) return false;
        if (now_ms - asked_ms_ < uint64_t(lock_grace_ms)) return true;
        return dash::lockHeldBy(reader_, NBTDASH_LOCK);
    }

    bool loading(uint64_t now_ms) {
        if (loaded_) return false;
        if (!model_.carKnown()) return !gave_up_;
        const uint64_t since = asked_ms_ > visit_ms_ ? asked_ms_ : visit_ms_;
        loaded_ = model_.readSince(visit_ms_) || gave_up_ || !model_.readMask() ||
                  (was_running_ && now_ms - since >= uint64_t(no_reading_ms));
        return !loaded_;
    }

    // what the reader is asked for: the values the settings show, none while a fault scan is awaited (it is the only
    // request then); the scan id goes up each time the fault screen opens
    void ask(uint64_t now_ms) {
        const bool running = this->running(now_ms);
        if (running && starts_ && now_ms - asked_ms_ >= good_run_ms) starts_ = 0;
        if (was_running_ && !running) {
            char message[64];
            snprintf(message, sizeof message, "reader gone after %us", unsigned((now_ms - asked_ms_) / 1000));
            page_runtime::log(files.page_log, message);
        }
        was_running_ = running;
        // the ignition guard: no want file, so a running reader pauses and leaves 10 s later, and none is started
        const bool engine = engine_ms_ && now_ms >= engine_ms_ && now_ms - engine_ms_ < uint64_t(engine_grace_ms);
        model_.waitEngine(!engine);
        if (!engine) {
            unlink(files.want);
            if (!waiting_) page_runtime::log(files.page_log, "engine not running: nothing is asked of the car");
            waiting_ = true;
            return;
        }
        if (waiting_) page_runtime::log(files.page_log, "engine running: the reader may ask the car");
        waiting_ = false;
        if (!running && now_ms - visit_ms_ < uint64_t(settle_ms)) return;
        // every value the settings show (all of them until the car is known), none until the fault screen's scan is in
        const unsigned mask = model_.screen() == dash_page::Model::kFaults && !model_.scanned() ? 0u :
                              model_.carKnown() ? model_.readMask() : 0xFFFFu;
        char line[48];
        const unsigned scan = model_.screen() == dash_page::Model::kFaults ? model_.scanWanted() : 0u;
        const int size = snprintf(line, sizeof line, "W1 %llu %u %u\n", (unsigned long long)now_ms, mask, scan);
        if (size <= 0 || size >= int(sizeof line) || !publish(files.want, files.want_tmp, line, size)) {
            unlink(files.want);
            return;
        }
        if (running || (starts_ && recent(now_ms, asked_ms_, starts_ < fast_starts ? retry_ms : slow_retry_ms))) return;
        if (starts_ >= unsigned(max_starts)) {   // six starts in a row that never ran a minute: stop for this visit
            if (!gave_up_) {
                gave_up_ = true;
                page_runtime::log(files.page_log, "reader not started again this visit (6 short runs); CDS values only");
            }
            return;
        }
        ++starts_;
        ++launches_;
        asked_ms_ = now_ms;
        reader_ = launch(files.reader);
        options_.readerStarted(reader_);
        was_running_ = reader_ > 1;
        char message[72];
        snprintf(message, sizeof message, "reader start #%u (%u since the last good run) pid=%d", launches_, starts_,
                 int(reader_));
        page_runtime::log(files.page_log, message);
    }

    void collect(uint64_t now_ms) {
        if (read_ms_ && now_ms - read_ms_ < read_every_ms) return;
        read_ms_ = now_ms;
        if (!model_.carKnown() || !car_ms_ || now_ms - car_ms_ >= car_every_ms) {
            car_ms_ = now_ms;
            if (page_runtime::read_record(NBTDASH_RECORD_CAR, record_, sizeof record_)) model_.car(record_, NBTDASH_PROFILES);
        }
        if (!model_.carKnown()) return;
        if (page_runtime::read_record(NBTDASH_RECORD_VALUES, record_, sizeof record_)) model_.values(record_);
        // up to 32 KB that stay the same for minutes: only its first line, which names the scan, until that changes
        char head[64];
        if (page_runtime::first_line(NBTDASH_RECORD_FAULTS, head, sizeof head) && !model_.hasFaults(head) &&
            page_runtime::read_record(NBTDASH_RECORD_FAULTS, record_, sizeof record_)) model_.faults(record_);
    }
};
}

#endif
