// SPDX-License-Identifier: GPL-3.0-only
// NBT Dash's OPTION > Settings (panel/layout.py option_pages writes the pages; platform/idrive/option_pages.hpp runs
// them on the page's dispatcher):
//   - Screens: a checkbox per value of the Engine screen and one for the DPF button (a petrol never has it). The choice
//     is kept in the app's folder ("settings", S1 and a hex mask of what is switched off); the page reads it at each
//     visit (dash.hpp), shows the ticked values, and asks the reader only for what it shows
//   - About: what the app is, the version (the installer's "version" and the build's "build-id"), who built it, the
//     engine and gearbox the reader found (its car record in RAM), licences and credits
//   - Developer: reboot the head unit (valinet's nbt_reset, after a Yes/No page), restart the reader, its state and the
//     end of its log, reset the settings, switch NBT Dash off from the next start (the startup guard's "disabled")
// Nothing here talks to the car's control units. Only Reboot sends anything, through nbt_reset, to the head unit.
#ifndef APPS_NBT_DASH_PAGE_OPTIONS_HPP
#define APPS_NBT_DASH_PAGE_OPTIONS_HPP

#include "apps/nbt-dash/page/model.hpp"
#include "apps/nbt-dash/page/plan.hpp"
#include "apps/nbt-dash/ram_files.h"
#include "core/lock.hpp"
#include "platform/idrive/data_table.hpp"
#include "platform/idrive/option_pages.hpp"
#include "platform/idrive/page_runtime.hpp"
#include "platform/idrive/startup_guard.hpp"
#include <fcntl.h>
#include <signal.h>
#ifdef __QNX__
#include <spawn.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifndef NBTDASH_LOCK
#define NBTDASH_LOCK NBT_DASH_SHARED_LOCK
#endif

#ifndef NBTDASH_OPTIONS_HOME
#define NBTDASH_OPTIONS_HOME NBTDASH_HOME
#define NBTDASH_OPTIONS_RAM "/fs/ram3/nbtdash"
#endif

namespace dash_page {

// the settings file: which values are switched off. Missing or unreadable: everything shows
struct Settings {
    static unsigned load(const char* path) {
        char line[32];
        if (!page_runtime::first_line(path, line, sizeof line) || strncmp(line, "S1 ", 3)) return 0;
        char* end = 0;
        const unsigned long mask = strtoul(line + 3, &end, 16);
        return end != line + 3 && !*end ? unsigned(mask) & Model::kChoiceMask : 0;
    }
    static bool save(const char* directory, const char* path, const char* temporary, unsigned mask) {
        char line[32];
        snprintf(line, sizeof line, "S1 %x\n", mask & Model::kChoiceMask);
        return page_guard::write_file(directory, path, temporary, line);
    }
};

class Options {
public:
    typedef OptionIds Ids;
    enum Job {
        kDashboard, kChoice,                       // kChoice + i: the checkbox of choice i was pressed
        kAbout = kChoice + Model::kChoices, kDeveloper, kRebootAsk, kRebooting, kReader, kOffAsk, kOffYes, kOffDone,
        kRestart, kReset, kDpfButton, kJobs, kResetFailed = kJobs   // kResetFailed: only a note, never a job
    };

    Options()
        : pages_(run, this), home_(NBTDASH_OPTIONS_HOME), settings_(NBTDASH_OPTIONS_HOME "/settings"),
          settings_tmp_(NBTDASH_OPTIONS_HOME "/settings.tmp"), proven_(NBTDASH_OPTIONS_HOME "/proven"),
          disabled_(NBTDASH_OPTIONS_HOME "/disabled"), disabled_tmp_(NBTDASH_OPTIONS_HOME "/disabled.tmp"),
          version_(NBTDASH_OPTIONS_HOME "/version"), build_(NBTDASH_OPTIONS_HOME "/build-id"),
          reset_(NBTDASH_OPTIONS_HOME "/nbt_reset"), car_(NBTDASH_OPTIONS_RAM "-car"),
          reader_log_(NBTDASH_OPTIONS_RAM "-reader.log"), restart_(NBTDASH_OPTIONS_RAM "-restart"),
          reboot_log_(NBTDASH_OPTIONS_RAM "-reboot.log"), lock_(NBTDASH_LOCK), rebooted_ms_(0), note_(0), offWritten_(0), dpf_(-1), launched_(0) {
        text_[0] = 0;
    }

    // from the page's constructor
    void attach(bmw::PluginApp& page) {
        pages_.attach(page);
        const unsigned shown[][2] = {{Ids::dashboard, kDashboard}, {Ids::about, kAbout}, {Ids::developer, kDeveloper},
                                     {Ids::reboot_ask, kRebootAsk}, {Ids::rebooting, kRebooting},
                                     {Ids::reader, kReader}, {Ids::off_ask, kOffAsk}, {Ids::off_done, kOffDone}};
        for (unsigned i = 0; i < sizeof shown / sizeof shown[0]; ++i) pages_.onShown(shown[i][0], shown[i][1]);
        for (unsigned i = 0; i < unsigned(Model::kChoices); ++i) pages_.onAction(Ids::choice_action + i, kChoice + i);
        pages_.onAction(Ids::restart, kRestart);
        pages_.onAction(Ids::reset, kReset);
        pages_.onAction(Ids::off_yes, kOffYes);
    }
    void close() { pages_.close(); }
    bool attached() const { return pages_.attached(); }

    // the DPF toolbar button is there or not: called on each tick under the page lock, so it only notes a change; the
    // dispatcher tells iDrive
    void dpfButton(bool on) {
        if (!attached() || dpf_ == int(on)) return;
        dpf_ = on;
        pages_.ask(kDpfButton);
    }

    // the page started a reader (dash.hpp, under the page lock); read on the dispatcher
    void readerStarted(pid_t pid) { launched_ = pid; }

    // the driver's choice, read at each visit
    unsigned hidden() const { return Settings::load(settings_); }

    // how nbt_reset is started (a process of its own, its output in RAM); the PC tests count the starts instead
    typedef pid_t (*Spawn)(const char* program, const char* log);
    static Spawn& spawner() {
        static Spawn spawn = &spawnLogged;
        return spawn;
    }

    // test paths (the PC tests run in a folder of their own)
    void paths(const char* home, const char* settings, const char* settings_tmp, const char* proven,
               const char* disabled, const char* disabled_tmp, const char* car, const char* reader_log,
               const char* restart) {
        home_ = home; settings_ = settings; settings_tmp_ = settings_tmp; proven_ = proven; disabled_ = disabled;
        disabled_tmp_ = disabled_tmp; car_ = car; reader_log_ = reader_log; restart_ = restart;
    }

private:
    page_runtime::OptionPages pages_;
    const char *home_, *settings_, *settings_tmp_, *proven_, *disabled_, *disabled_tmp_, *version_, *build_, *reset_;
    const char *car_, *reader_log_, *restart_, *reboot_log_, *lock_;
    uint64_t rebooted_ms_;
    unsigned note_;          // what the Developer page's line says: 0 the state, else the last action's result
    int offWritten_;         // Switch off: 1 written, -1 not written, 0 not pressed
    volatile int dpf_;       // the DPF button: 1 there, 0 not, -1 as the description has it (not there)
    volatile pid_t launched_;   // the reader the page started last, 0: none yet
    char text_[2048];        // the dispatcher's own: a log's end, or a line

    static pid_t spawnLogged(const char* program, const char* log) {
#ifndef __QNX__
        (void)program; (void)log;
        return -1;   // a PC never reboots anything: the tests count the starts through spawner()
#else
        char path[160];
        if (snprintf(path, sizeof path, "%s", program) >= int(sizeof path)) return -1;
        char* args[] = {path, 0};
        char libs[] = "LD_LIBRARY_PATH=/lib:/opt/sys/lib:/boot/lib:/opt/hmi/lib:/usr/lib";   // libsocket (valinet)
        char paths[] = "PATH=/bin:/usr/bin:/boot/bin";
        char* env[] = {libs, paths, 0};
        struct inheritance inh;
        memset(&inh, 0, sizeof inh);
        inh.flags = SPAWN_SETGROUP | SPAWN_SETSIGDEF | SPAWN_SETSIGMASK | SPAWN_NOZOMBIE;
        inh.pgroup = SPAWN_NEWPGROUP;
        sigfillset(&inh.sigdefault);
        sigemptyset(&inh.sigmask);
        const int fd = open(log, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) return -1;
        const int fds[] = {SPAWN_FDCLOSED, fd, fd};
        const pid_t pid = spawn(path, 3, fds, &inh, args, env);
        ::close(fd);
        return pid;
#endif
    }

    static void run(void* owner, unsigned job) { static_cast<Options*>(owner)->work(job); }

    bmw::PluginApp& page() { return *pages_.page(); }
    void say(unsigned model, const char* words) { page().updateModel(model, words); }

    void ticks(unsigned hidden) {
        for (unsigned i = 0; i < unsigned(Model::kChoices); ++i)
            page().updateModel(Ids::choice_tick + i, !(hidden & (1u << i)));
    }

    bool proven() const { return access(proven_, F_OK) == 0; }

    // the reader the page started, while it holds the shared tunnel lock (another app's reader takes the same lock;
    // the reader's log is no help: its "start pid=" line soon leaves the end of the log)
    pid_t reader() const {
        const pid_t pid = launched_;
        if (pid <= 1 || kill(pid, 0) != 0) return 0;
        return dash::lockHeldBy(pid, lock_) ? pid : 0;
    }

    void developerLine() {
        char line[160];
        const pid_t pid = reader();
        if (note_ == kRestart) snprintf(line, sizeof line, "%s", pid ? "Restart asked: the reader ends within 2 s and starts "
                                        "again on the dashboard." : "The reader is not running: it starts on the dashboard.");
        else if (note_ == kReset) snprintf(line, sizeof line, "Settings reset: every value shows again.");
        else if (note_ == kResetFailed) snprintf(line, sizeof line, "Settings not reset: the file could not be written.");
        else snprintf(line, sizeof line, "Reader %s. %s", pid ? "running" : "not running (it runs on the dashboard)",
                      proven() ? "Startup proven." : "First start not proven yet (2 minutes).");
        say(Ids::developer_line, line);
    }

    // a line of the car record (I1 <unit> <state> <index> <sgbd> <file>) for About
    void unitLine(const char* record, const char* unit, const char* name, char* out, unsigned size) {
        snprintf(out, size, "%s: not known yet (open the dashboard once)", name);
        for (const char* p = record; *p;) {
            char line[200];
            if (!nextLine(p, line, sizeof line)) break;
            const char* q = line;
            char tag[8], u[8], state[16], index[16], sgbd[32], file[64];
            if (!word(q, tag, sizeof tag) || strcmp(tag, "I1") || !word(q, u, sizeof u) || strcmp(u, unit) ||
                !word(q, state, sizeof state) || !word(q, index, sizeof index) || !word(q, sgbd, sizeof sgbd) ||
                !word(q, file, sizeof file)) continue;
            if (!strcmp(state, "silent")) snprintf(out, size, "%s: no answer (%s)", name, file);
            else snprintf(out, size, "%s: %s (%s)", name, sgbd, file);
        }
    }

    // whichever of the press and the page's focus comes first, the line ends up right
    void offLine() {
        say(Ids::off_done_line, offWritten_ < 0 ? "Not switched off: the file could not be written." :
            access(disabled_, F_OK) == 0 ? "NBT Dash is off from the next start. The installer's Switch on brings it back." :
            "Switching off ...");
    }

    void about() {
        char line[160];
        unsigned i = 0;
        say(Ids::about_line + i++, "NBT Dash: engine, fault codes and DPF for the original NBT");
        page_runtime::version_line(version_, build_, line, sizeof line);
        say(Ids::about_line + i++, line);
        say(Ids::about_line + i++, page_runtime::kAuthor);
        char record[512];
        if (!page_runtime::read_record(car_, record, sizeof record)) record[0] = 0;
        unitLine(record, "12", "Engine", line, sizeof line);
        say(Ids::about_line + i++, line);
        unitLine(record, "18", "Gearbox", line, sizeof line);
        say(Ids::about_line + i++, line);
        say(Ids::about_line + i++, "Credits: valinet (nbt-aacp), JayJay3071 (nbt-android-auto),");
        say(Ids::about_line + i++, "Kammelleon (myNBT-iD4-Apps), cosminr86 (F10 iDrive dashboard)");
        say(Ids::about_line + i++, page_runtime::kLicence);
    }

    void readerPage() {
        char state[96];
        const pid_t pid = reader();
        if (pid) snprintf(state, sizeof state, "Reader running, pid %d", int(pid));
        else snprintf(state, sizeof state, "Reader not running (it runs while the dashboard is open)");
        page_runtime::tail(reader_log_, text_, sizeof text_);
        bmw::DataTable<1> rows;
        unsigned r = 0;
        rows.put(r++, 0, state);
        if (!text_[0]) rows.put(r++, 0, "No reader log in RAM since the last restart.");
        // the newest lines first, at most 16; of the lines in the tail the last 64 are kept
        char* lines[64];
        unsigned n = 0;
        for (char* p = text_; *p;) {
            lines[n++ % 64] = p;
            char* nl = strchr(p, '\n');
            if (!nl) break;
            *nl = 0;
            p = nl + 1;
        }
        for (unsigned k = 0; k < n && k < 64 && r < 17; ++k)
            if (lines[(n - 1 - k) % 64][0]) rows.put(r++, 0, lines[(n - 1 - k) % 64]);
        page().updateModel(Ids::reader_list, rows);
    }

    void work(unsigned job) {
        if (job == kDashboard) { ticks(Settings::load(settings_)); return; }
        if (job >= unsigned(kChoice) && job < unsigned(kChoice + Model::kChoices)) {
            const unsigned before = Settings::load(settings_), after = before ^ (1u << (job - kChoice));
            const bool saved = Settings::save(home_, settings_, settings_tmp_, after);
            if (!saved) page_runtime::log(RAM3_NBTDASH_PAGE_LOG, "settings: not saved");
            ticks(saved ? after : before);   // the boxes show what the next visit uses
            return;
        }
        switch (job) {
        case kAbout: about(); return;
        case kDpfButton: page().setProperty(Ids::dpf_button, 3, bmw::Parcel(dpf_ == 1)); return;   // 3: visible
        case kDeveloper: note_ = 0; developerLine(); return;
        case kRebootAsk:
            say(Ids::reboot_line, proven() ? "Reboot the head unit now?" :
                "Reboot now? NBT Dash has not run 2 minutes since its install: it switches itself off.");
            return;
        case kRebooting: {
            const uint64_t now = page_runtime::now_ms();
            if (rebooted_ms_ && now - rebooted_ms_ < 60000) return;   // once a minute at most
            rebooted_ms_ = now;
            const pid_t pid = spawner()(reset_, reboot_log_);
            page_runtime::log(RAM3_NBTDASH_PAGE_LOG, pid > 0 ? "reboot: nbt_reset started" : "reboot: nbt_reset not started");
            say(Ids::rebooting_line, pid > 0 ? "Rebooting ... (nothing after a minute: see /fs/ram3/nbtdash-reboot.log)" :
                                               "nbt_reset could not be started.");
            return;
        }
        case kReader: readerPage(); return;
        case kOffAsk: say(Ids::off_line, "Switch NBT Dash off from the next start? The installer switches it on."); return;
        case kOffYes: {
            const bool off = page_guard::write_file(home_, disabled_, disabled_tmp_,
                                                    "switched off in iDrive (Settings > Developer)\n");
            page_runtime::log(RAM3_NBTDASH_PAGE_LOG, off ? "switched off in Settings" : "switch off: not written");
            offWritten_ = off ? 1 : -1;
            offLine();
            return;
        }
        case kOffDone: offLine(); return;
        case kRestart: {
            const pid_t pid = reader();
            if (pid) {
                const int fd = open(restart_, O_WRONLY | O_CREAT | O_TRUNC, 0644);
                if (fd >= 0) ::close(fd);
            }
            note_ = kRestart;
            developerLine();
            return;
        }
        case kReset: {
            const bool saved = Settings::save(home_, settings_, settings_tmp_, 0);
            note_ = saved ? unsigned(kReset) : unsigned(kResetFailed);
            developerLine();
            return;
        }
        }
    }
};

}

#endif
