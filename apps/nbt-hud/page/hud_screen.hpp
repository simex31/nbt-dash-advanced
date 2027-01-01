// SPDX-License-Identifier: GPL-3.0-only
// nbt-hud's iDrive page as a screen of the wrapper page platform (platform/wrapper-page): a list page as BMW's own,
// with a checkbox for the HUD rpm and a line with what the service nbt_hud is doing (its status line's code). Below
// them: HUD settings, with Config (checkboxes for the gear and the bar's confirmation), Bar max rpm, About and, as lines
// of its own, which cluster the service recognised. Once the HUD rpm is on, from 5 s after iDrive created the page and shown or not, it also passes iDrive's
// driving.gear on to the service and keeps iDrive subscribed to the engine speed, which the service hears on MOST.
//
// Resource rules, as NBT Dash's page (apps/nbt-dash/page/dash.hpp): no heap, the status line opened, read (at most
// 319 bytes) and closed in one go every 500 ms and only while the page is shown (Config reads it when opened or
// pressed and for 6 s after, HUD settings when opened and for a minute after), a switch file written only on a press of its button or checkbox. The page does not
// start or stop the service: the plugin's entry starts it once per boot.
#ifndef APPS_NBT_HUD_PAGE_HUD_SCREEN_HPP
#define APPS_NBT_HUD_PAGE_HUD_SCREEN_HPP

#include "apps/nbt-hud/bar_rpm.hpp"
#include "apps/nbt-hud/codes.hpp"
#include "apps/nbt-hud/gear.hpp"
#include "apps/nbt-hud/sport.hpp"
#include "apps/nbt-hud/page/plan.hpp"
#include "apps/nbt-hud/ram_files.h"
#include "platform/idrive/option_pages.hpp"
#include "platform/idrive/wakeup.hpp"
#include "platform/wrapper-page/screen.hpp"
#include "platform/wrapper-page/session.hpp"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef NBTHUD_PAGE_STATUS
#define NBTHUD_PAGE_STATUS RAM3_NBTHUD_STATUS
#define NBTHUD_PAGE_DRAW NBTHUD_DRAW
#define NBTHUD_PAGE_BAR_ACK NBTHUD_BAR_ACK
#define NBTHUD_PAGE_GEAR NBTHUD_GEAR
#define NBTHUD_PAGE_LEVER NBTHUD_LEVER
#define NBTHUD_PAGE_BAR_RPM NBTHUD_BAR_RPM
#define NBTHUD_PAGE_AREA RAM3_NBTHUD_AREA
#define NBTHUD_PAGE_NAV RAM3_NBTHUD_NAV
#define NBTHUD_PAGE_GEAR_NOW RAM3_NBTHUD_GEAR
#define NBTHUD_PAGE_MODE_NOW RAM3_NBTHUD_MODE
#define NBTHUD_PAGE_GEAR_AFTER_MS 5000
#define NBTHUD_PAGE_CONFIRM_MS 1000
#define NBTHUD_PAGE_CLUSTER_MS 1000
#define NBTHUD_PAGE_GEAR_ASK_MS 2000
#endif
#ifndef NBTHUD_PAGE_HOME
#define NBTHUD_PAGE_HOME NBTHUD_HOME
#endif

namespace wrapper_page {

class HudScreen : public Screen {
public:
    enum { read_every_ms = 500, stale_ms = 6000, status_size = 320 };

    HudScreen() : code_(hud::kCodeNotRunning), on_(false), read_ms_(0), changed_ms_(0), dirty_(true), options_(run, this),
                  gearClock_(gearDue, this), confirmClock_(confirmDue, this), clusterClock_(clusterDue, this),
                  confirmLooks_(0), confirmSame_(0), clusterLooks_(0), clusterSame_(0),
                  gear_(-1), mode_(-1), gearAsked_(false), gearAsks_(0), modeAsks_(0) { last_[0] = 0; confirmLast_[0] = 0; clusterLast_[0] = 0; }

    // HUD settings > Config, Bar max rpm and About (panel/layout.py option_pages): filled each time they come into view, on the page's
    // dispatcher (platform/idrive/option_pages.hpp)
    void attach(bmw::PluginApp& page) {
        options_.attach(page);
        options_.onShown(hud_page::OptionIds::settings, kCluster);
        options_.onShown(hud_page::OptionIds::about, kAbout);
        options_.onShown(hud_page::OptionIds::config, kConfig);
        options_.onAction(hud_page::OptionIds::gear_none, kGearNone);
        options_.onAction(hud_page::OptionIds::gear_a, kGearA);
        options_.onAction(hud_page::OptionIds::gear_b, kGearB);
        options_.onAction(hud_page::OptionIds::gear_c, kGearC);
        options_.onAction(hud_page::OptionIds::gear_d, kGearD);
        options_.onShown(hud_page::OptionIds::bar_rpm, kBarRpm);
        for (unsigned i = 0; i < unsigned(hud::kBarRpmCount); ++i)
            options_.onAction(hud_page::OptionIds::bar_rpm_pick + i, kBarRpmPick + i);
        options_.onAction(hud_page::OptionIds::bar_ack, kBarAck);
        options_.onAction(hud_page::OptionIds::lever, kLever);
        options_.onShown(hud_page::OptionIds::areas, kAreas);
        for (unsigned i = 0; i < unsigned(hud_page::OptionIds::area_count); ++i) {
            options_.onAction(hud_page::OptionIds::area_pick + i, kAreaPick + i);
            unlink(areaFile(i));                 // a test ends with iDrive's next start
        }
        options_.onShown(hud_page::OptionIds::nav, kNav);
        options_.onAction(hud_page::OptionIds::nav_pick, kNavPick);
        unlink(NBTHUD_PAGE_NAV);                 // and so does the log
        unlink(NBTHUD_PAGE_GEAR_NOW);            // from before iDrive's last restart
        unlink(NBTHUD_PAGE_MODE_NOW);
        gearClock_.arm(NBTHUD_PAGE_GEAR_AFTER_MS, 0);
    }
    // starts the process that asks the gearbox (entry.cpp); none in the PC tests but their own. One that runs already stays alone
    typedef void (*Start)();
    static Start& leverStart() { static Start start = 0; return start; }
    void detach() { gearClock_.close(); confirmClock_.close(); clusterClock_.close(); options_.close(); }
    const page_runtime::OptionPages& options() const { return options_; }

    // no pictures: the page's rows are iDrive's own, filled by the job kMain
    unsigned first() const { return 0; }
    unsigned count() const { return 0; }
    unsigned readings() const { return 0; }

    void enter() { read_ms_ = 0; dirty_ = true; }

    // the checkbox: the HUD rpm on or off. The service reads the file twice a second. iDrive's thread, under the page
    // lock: the tick follows on the dispatcher
    void press() {
        on_ = turn(NBTHUD_PAGE_DRAW, access(NBTHUD_PAGE_DRAW, F_OK) == 0);
        options_.ask(kMain);
    }

    // every tick while shown: the status line, at most every 500 ms; one that stands still for 6 s is a service gone
    void expire(uint64_t now_ms) {
        if (read_ms_ && now_ms - read_ms_ < read_every_ms) return;
        read_ms_ = now_ms;
        char text[status_size] = {0};
        const int fd = open(NBTHUD_PAGE_STATUS, O_RDONLY);
        if (fd >= 0) {
            size_t got = 0;
            while (got < sizeof text - 1) {
                const ssize_t n = read(fd, text + got, sizeof text - 1 - got);
                if (n < 0 && errno == EINTR) continue;
                if (n <= 0) break;
                got += size_t(n);
            }
            close(fd);
            text[got] = 0;
        }
        if (strcmp(text, last_)) {
            strncpy(last_, text, sizeof last_ - 1);
            last_[sizeof last_ - 1] = 0;
            changed_ms_ = now_ms;
        }
        int code = hud::kCodeNotRunning;
        if (!strncmp(text, "code=", 5)) code = atoi(text + 5);
        if (code < 0 || code >= hud::kCodeCount || !text[0]) code = hud::kCodeNotRunning;
        // a stopped service writes its last line once; anything else that stands still is gone
        if (code != hud::kCodeStopped && now_ms - changed_ms_ > stale_ms) code = hud::kCodeNotRunning;
        // the draw file too: the installer and the service's draw guard change it as well
        const bool on = access(NBTHUD_PAGE_DRAW, F_OK) == 0;
        if (code == code_ && on == on_ && !dirty_) return;
        code_ = code;
        on_ = on;
        dirty_ = false;
        options_.ask(kMain);
    }

    void select(const WrapperData&, unsigned*) {}
    void blank(unsigned*) {}

    // what each code of codes.hpp says: short, the split screen has room for about 23 characters
    static const char* words(int code) {
        static const char* const lines[] = {
            "Service not running",
            "Starting",
            "Off",
            "Shown in the HUD",
            "Waiting: phone guides",
            "Waiting: iDrive guides",
            "Waiting: no rpm yet",
            "Waiting: rpm stopped",
            "Refused by the cluster",
            "Waiting: no MOST link",
            "Stopped",
            "iDrive is restarting",
            "No answer from the HUD",
            "HUD is off in iDrive",
            "Asking the cluster",
            "Cluster not recognised",
            "No HUD in this car",
            "Flash took no mark",
            "Waiting: HUD not used"};
        return lines[code >= 0 && code < int(sizeof lines / sizeof lines[0]) ? code : 0];
    }

    // the two lines below Config's checkboxes; iDrive cuts a line after about 46 characters
    static const char* const* confirmLines(int confirm) {
        static const char* const lines[][hud_page::OptionIds::config_lines] = {
            {"Off. Comes on by itself if the HUD needs it.", "Tick it only if the bar does not move."},
            {"On, as chosen here. Phone arrows can be late.", "Unticked, it comes on by itself if needed."},
            {"On by itself: this HUD takes the bar only so.", "Phone arrows can then come 20 s late."}};
        return lines[confirm >= 0 && confirm <= hud::kConfirmNeeded ? confirm : 0];
    }

    // the lines below HUD settings' entries: which cluster, what it looks like, and its HUD. Short, as words(): beside the page's
    // menu there is no more room
    typedef const char* ClusterLines[hud_page::OptionIds::cluster_lines];
    static void clusterLines(int cluster, int asked, int hud, ClusterLines& lines) {
        static const char* const names[hud::kClusterTypes] = {
            "Cluster: not known", "Cluster: 6WA-full", "Cluster: 6WA-full China", "Cluster: 6WA-extended", "Cluster: 6WA-extended",
            "Cluster: 6WB", "Cluster: 6WB"};
        static const char* const looks[hud::kClusterTypes] = {
            "", "Display under the dials", "Display under the dials", "Display on the right", "Display on the right",
            "One large display", "One large display"};
        static const char* const huds[] = {"HUD: on or off unknown", "HUD: on", "HUD: off in iDrive", "HUD: none in this car", "HUD: not used right now"};
        if (cluster < 0 || cluster >= hud::kClusterTypes) cluster = hud::kClusterUnknown;
        if (hud < 0 || hud > hud::kHudInCluster) hud = hud::kHudNotSaid;
        lines[0] = cluster == hud::kClusterUnknown && asked == hud::kAskedNow ? "Cluster: being asked" : names[cluster];
        lines[1] = looks[cluster];
        lines[2] = huds[hud];
        if (cluster != hud::kClusterUnknown) {
            // from the last start: what its HUD does is not known before the cluster was asked
            if (asked == hud::kAskedNot) lines[2] = "As at the last start";
            if (asked == hud::kAskedNoAnswer) lines[2] = "No answer this time";
            return;
        }
        lines[1] = asked == hud::kAskedNot ? "It is asked once the" : asked == hud::kAskedNow ? "" : "It did not answer, so";
        lines[2] = asked == hud::kAskedNot ? "HUD rpm is switched on" : asked == hud::kAskedNow ? "" : "nothing is drawn";
    }

    int code() const { return code_; }
    bool on() const { return on_; }

private:
    enum { kConfirmLooks = 6, kClusterLooks = 60, kGearQuickAsks = 15, kGearAsks = 60 };
    enum Job { kMain, kAbout, kConfig, kGearNone, kGearA, kGearB, kGearC, kGearD, kBarAck, kConfirmAgain, kSubscribe, kGearAsk,
               kLever, kCluster, kClusterAgain, kBarRpm,
               kBarRpmPick, kBarRpmPickEnd = kBarRpmPick + hud::kBarRpmCount,
               kAreas, kAreaPick, kAreaPickEnd = kAreaPick + hud_page::OptionIds::area_count,
               kNav = kAreaPickEnd, kNavPick };

    static const char* areaFile(unsigned i) {
        static const char* const files[hud_page::OptionIds::area_count] = {NBTHUD_PAGE_AREA "1", NBTHUD_PAGE_AREA "2", NBTHUD_PAGE_AREA "3"};
        return files[i];
    }

    // a switch that is a file, there or not (nobody reads what is in it): turned over; what it is now. The page's
    // checkbox comes here under the page lock, so only this file is flushed, not the whole file system
    static bool turn(const char* path, bool on) {
        if (on) return !(unlink(path) == 0 || access(path, F_OK) != 0);
        const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) return false;
        const bool ok = write(fd, "1\n", 2) == 2 && fsync(fd) == 0;
        return close(fd) == 0 && ok;
    }
    // a choice whose text the service reads: replaced in one step, so neither the service nor a power cut meets half
    static bool choose(const char* path, const char* temporary, const char* text) {
        return page_guard::write_file(NBTHUD_PAGE_HOME, path, temporary, text);
    }

    int code_;
    bool on_;
    uint64_t read_ms_, changed_ms_;
    char last_[status_size];
    bool dirty_;               // the rows must be written again; only the dispatcher uses it, as code_
    page_runtime::OptionPages options_;
    page_runtime::Wakeup gearClock_, confirmClock_, clusterClock_;
    // only the dispatcher uses these: looks at the confirmation still to come, and how many found the same status line
    unsigned confirmLooks_, confirmSame_;
    char confirmLast_[status_size];
    unsigned clusterLooks_, clusterSame_;   // the same for the cluster's lines
    char clusterLast_[status_size];
    volatile int gear_;        // the last driving.gear, written by iDrive's delivery only
    volatile int mode_;        // the last driving.mode, written by iDrive's delivery only
    bool gearAsked_;           // subscribed; written on the dispatcher, before gearClock_ is armed again
    unsigned gearAsks_, modeAsks_;

    // only once the HUD rpm is on: until then nothing is asked of iDrive, and the draw file is looked at every 5 s
    static void gearDue(void* owner, unsigned) {
        HudScreen& s = *static_cast<HudScreen*>(owner);
        if (s.gearAsked_) s.options_.ask(kGearAsk);
        else if (access(NBTHUD_PAGE_DRAW, F_OK) == 0) s.options_.ask(kSubscribe);
        else s.gearClock_.arm(NBTHUD_PAGE_GEAR_AFTER_MS, 0);
    }

    // on the page's dispatcher, once. iDrive then tells every change (interval 0, as nbt-aacp on this car); the handler
    // stays, as the platform's own (page.cpp close)
    void subscribe(bmw::PluginApp& page) {
        if (gearAsked_) return;
        gearAsked_ = true;
        bmw::BasicString<char> name("driving.gear");
        const bmw::CdsDelegate handler = {this, gearChanged};
        page.cdsAddPropertyChangedEventHandler(name, 0, handler);
        note("CDS driving.gear subscribed");
        bmw::BasicString<char> mode("driving.mode");
        const bmw::CdsDelegate modeHandler = {this, modeChanged};
        page.cdsAddPropertyChangedEventHandler(mode, 0, modeHandler);
        note("CDS driving.mode subscribed");
        // the car sends the engine speed on MOST only while somebody in iDrive wants it: without this the service heard
        // none until another page asked (F15, 2026-12-28)
        bmw::BasicString<char> speed("engine.RPMSpeed");
        const bmw::CdsDelegate ignored = {this, rpmChanged};
        page.cdsAddPropertyChangedEventHandler(speed, 500, ignored);
        note("CDS engine.RPMSpeed subscribed");
        askGear(page);
    }
    // iDrive tells changes only: a P or Comfort that stood before the subscription would otherwise wait for the first
    // change. So both driving.gear and driving.mode are asked for with a read-only Get until known: every 2 s, after
    // 15 times every 10 s, at most 60 times (8 minutes)
    void askGear(bmw::PluginApp& page) {
        const bool needGear = !hud::gearLetter(gear_) && gearAsks_ < unsigned(kGearAsks);
        const bool needMode = !hud::driveModeLabel(mode_) && modeAsks_ < unsigned(kGearAsks);
        if (!needGear && !needMode) return;
        if (needGear) {
            if (!gearAsks_++) note("CDS driving.gear asked for");
            bmw::BasicString<char> name("driving.gear");
            const bmw::CdsDelegate handler = {this, gearAnswered};
            page.cdsGetPropertyAsync(name, handler);
        }
        if (needMode) {
            if (!modeAsks_++) note("CDS driving.mode asked for");
            bmw::BasicString<char> name("driving.mode");
            const bmw::CdsDelegate handler = {this, modeAnswered};
            page.cdsGetPropertyAsync(name, handler);
        }
        const unsigned asks = needGear && needMode ? (gearAsks_ < modeAsks_ ? gearAsks_ : modeAsks_) : (needGear ? gearAsks_ : modeAsks_);
        gearClock_.arm(NBTHUD_PAGE_GEAR_ASK_MS * (asks < unsigned(kGearQuickAsks) ? 1 : 5), 0);
    }
    // the service reads the engine speed itself, ten times a second
    static bool rpmChanged(void*, const bmw::BasicString<unsigned short>&) { return true; }

    static int parseField(const bmw::BasicString<unsigned short>& value, const char* key) {
        const unsigned short* p = value.data();
        char text[96];
        size_t len = 0;
        while (p && p[len] && len < sizeof text - 1) { text[len] = p[len] < 0x80 ? char(p[len]) : '?'; ++len; }
        text[len] = 0;
        const char* at = strstr(text, key);
        if (!at) return 0;
        at += strlen(key);
        while (*at == ' ' || *at == '"') ++at;
        int number = 0;
        for (; *at >= '0' && *at <= '9'; ++at) if (number < 1000) number = number * 10 + (*at - '0');
        return number;
    }

    // {"gear":6} to the small RAM file the service reads, whole or not at all
    static bool gearChanged(void* object, const bmw::BasicString<unsigned short>& value) {
        HudScreen& s = *static_cast<HudScreen*>(object);
        const int number = parseField(value, "\"gear\":");
        if (number == s.gear_) return true;
        if (s.gear_ < 0) note("CDS driving.gear answers");
        s.gear_ = number;
        char text[16];
        const int n = snprintf(text, sizeof text, "%d\n", number);
        publish(NBTHUD_PAGE_GEAR_NOW, NBTHUD_PAGE_GEAR_NOW ".tmp", text, unsigned(n));
        return true;
    }

    // the answer to askGear; a late one, perhaps without a gear, must not replace what a change told meanwhile
    static bool gearAnswered(void* object, const bmw::BasicString<unsigned short>& value) {
        return hud::gearLetter(static_cast<HudScreen*>(object)->gear_) ? true : gearChanged(object, value);
    }

    // {"mode":4} to the small RAM file the service reads, whole or not at all
    static bool modeChanged(void* object, const bmw::BasicString<unsigned short>& value) {
        HudScreen& s = *static_cast<HudScreen*>(object);
        const int number = parseField(value, "\"mode\":");
        if (number == s.mode_) return true;
        if (s.mode_ < 0) note("CDS driving.mode answers");
        s.mode_ = number;
        char text[16];
        const int n = snprintf(text, sizeof text, "%d\n", number);
        publish(NBTHUD_PAGE_MODE_NOW, NBTHUD_PAGE_MODE_NOW ".tmp", text, unsigned(n));
        return true;
    }

    // the answer to askGear for driving.mode; a late one must not overwrite a known mode
    static bool modeAnswered(void* object, const bmw::BasicString<unsigned short>& value) {
        return hud::driveModeLabel(static_cast<HudScreen*>(object)->mode_) ? true : modeChanged(object, value);
    }

    static void run(void* owner, unsigned job) {
        bmw::PluginApp& page = *static_cast<HudScreen*>(owner)->options_.page();
        if (job == unsigned(kMain)) static_cast<HudScreen*>(owner)->rows(page);
        else if (job == unsigned(kAbout)) about(page);
        else if (job == unsigned(kCluster) || job == unsigned(kClusterAgain)) static_cast<HudScreen*>(owner)->cluster(page, job == unsigned(kCluster));
        else if (job == unsigned(kSubscribe)) static_cast<HudScreen*>(owner)->subscribe(page);
        else if (job == unsigned(kGearAsk)) static_cast<HudScreen*>(owner)->askGear(page);
        else if (job >= unsigned(kNav)) nav(page, job);
        else if (job >= unsigned(kAreas)) areas(page, job);
        else if (job >= unsigned(kBarRpm)) barRpm(page, job);
        else static_cast<HudScreen*>(owner)->config(page, job);
    }

    // the page's own rows; what iDrive did not take is written again at the next look at the status line
    void rows(bmw::PluginApp& page) {
        const bool tick = page.updateModel(hud_page::MainIds::on_tick, access(NBTHUD_PAGE_DRAW, F_OK) == 0);
        const bool line = page.updateModel(hud_page::MainIds::state_line, words(code_));
        if (!tick || !line) dirty_ = true;
    }

    // HUD settings > Config. The service reads the files twice a second: no restart needed
    void config(bmw::PluginApp& page, unsigned job) {
        typedef hud_page::OptionIds Ids;
        if (job == unsigned(kConfirmAgain)) { ++confirmSame_; confirmation(page); return; }
        // pressed while the cluster takes nothing else: it stays on, and the choice as it was
        if (job == unsigned(kBarAck) && !confirmNeeded()) turn(NBTHUD_PAGE_BAR_ACK, access(NBTHUD_PAGE_BAR_ACK, F_OK) == 0);
        // always one of No gear, Text (A), Large (B), Dial (C) and Sport (D) ticked, as Bar max rpm. No gear is no file
        if (job == unsigned(kGearNone)) unlink(NBTHUD_PAGE_GEAR);
        if (job == unsigned(kGearA) || job == unsigned(kGearB) || job == unsigned(kGearC) || job == unsigned(kGearD)) {
            const char design = job == unsigned(kGearA) ? 'A' : job == unsigned(kGearB) ? 'B' : job == unsigned(kGearC) ? 'C' : 'D';
            if (gearDesign() != design)
                choose(NBTHUD_PAGE_GEAR, NBTHUD_PAGE_GEAR ".tmp", design == 'A' ? "A\n" : design == 'B' ? "B\n" : design == 'C' ? "C\n" : "D\n");
        }
        // D, S or M: nothing asks the gearbox before this is ticked
        if (job == unsigned(kLever) && turn(NBTHUD_PAGE_LEVER, access(NBTHUD_PAGE_LEVER, F_OK) == 0) && leverStart()) leverStart()();
        page.updateModel(Ids::lever_tick, access(NBTHUD_PAGE_LEVER, F_OK) == 0);
        const char design = gearDesign();
        page.updateModel(Ids::gear_none_tick, design == 0);
        page.updateModel(Ids::gear_a_tick, design == 'A');
        page.updateModel(Ids::gear_b_tick, design == 'B');
        page.updateModel(Ids::gear_c_tick, design == 'C');
        page.updateModel(Ids::gear_d_tick, design == 'D');
        confirmLooks_ = kConfirmLooks;
        confirmation(page);
    }
    // the checkbox shows what the service does now, not only what was chosen: it changes to "with confirmation" by itself
    // when the cluster refuses the bar or a shape without it. That takes it up to some seconds after a press here (the bar
    // unticked, another gear), and no tick of the page comes while Config is open: so it is looked at again a few times
    void confirmation(bmw::PluginApp& page) {
        typedef hud_page::OptionIds Ids;
        const bool needed = confirmNeeded(), chosen = access(NBTHUD_PAGE_BAR_ACK, F_OK) == 0;
        page.updateModel(Ids::bar_ack_tick, needed || chosen);
        const char* const* const lines = confirmLines(needed ? hud::kConfirmNeeded : chosen ? hud::kConfirmChosen : hud::kConfirmOff);
        for (unsigned i = 0; i < unsigned(Ids::config_lines); ++i) page.updateModel(Ids::config_line + i, lines[i]);
        if (confirmLooks_) { --confirmLooks_; confirmClock_.arm(NBTHUD_PAGE_CONFIRM_MS, 0); }
    }
    static void confirmDue(void* owner, unsigned) { static_cast<HudScreen*>(owner)->options_.ask(kConfirmAgain); }
    // the service's word for it (codes.hpp), read afresh: code_ stands still while Config is open. A stopped service's line
    // says nothing, nor does one that 4 looks a second apart found unchanged (the service writes a new one every 2 s)
    bool confirmNeeded() {
        char text[status_size];
        if (!page_runtime::first_line(NBTHUD_PAGE_STATUS, text, sizeof text) || strncmp(text, "code=", 5)) return false;
        if (strcmp(text, confirmLast_)) { memcpy(confirmLast_, text, sizeof confirmLast_); confirmSame_ = 0; }
        const int code = atoi(text + 5);
        if (code == hud::kCodeNotRunning || code == hud::kCodeStopped || confirmSame_ >= 4) return false;
        const char* const at = strstr(text, " confirm=");
        return at && atoi(at + 9) == hud::kConfirmNeeded;
    }

    // HUD settings itself: which cluster the service recognised, from its status line. The recognition can end while the menu is
    // open, and no tick of the page comes then: looked at again once a second for a minute. A line that stands still is a
    // service gone, as in confirmNeeded()
    void cluster(bmw::PluginApp& page, bool opened) {
        typedef hud_page::OptionIds Ids;
        char text[status_size];
        const bool there = page_runtime::first_line(NBTHUD_PAGE_STATUS, text, sizeof text) && !strncmp(text, "code=", 5);
        const bool same = there && !strcmp(text, clusterLast_);
        if (opened) { clusterLooks_ = kClusterLooks; clusterSame_ = 0; }
        else clusterSame_ = same ? clusterSame_ + 1 : 0;
        if (there) memcpy(clusterLast_, text, sizeof clusterLast_); else clusterLast_[0] = 0;
        ClusterLines lines = {"Service not running", "", ""};
        const char* const at = there ? strstr(text, " cluster=") : 0;
        int type = 0, asked = 0, hud = 0;
        if (at && atoi(text + 5) != hud::kCodeStopped && clusterSame_ < 6 &&
            sscanf(at, " cluster=%d asked=%d hud=%d", &type, &asked, &hud) == 3) clusterLines(type, asked, hud, lines);
        else if (there && !at && clusterSame_ < 6) lines[0] = words(atoi(text + 5));     // starting, or stopped
        for (unsigned i = 0; i < unsigned(Ids::cluster_lines); ++i) page.updateModel(Ids::cluster_line + i, lines[i]);
        if (clusterLooks_) { --clusterLooks_; clusterClock_.arm(NBTHUD_PAGE_CLUSTER_MS, 0); }
    }
    static void clusterDue(void* owner, unsigned) { static_cast<HudScreen*>(owner)->options_.ask(kClusterAgain); }

    // HUD settings > Bar max rpm: always one of them ticked. Ticking another takes its place; pressing the ticked one
    // keeps it
    static void barRpm(bmw::PluginApp& page, unsigned job) {
        if (job >= unsigned(kBarRpmPick)) {
            char text[8];
            snprintf(text, sizeof text, "%d\n", hud::barRpmAt(job - kBarRpmPick));
            choose(NBTHUD_PAGE_BAR_RPM, NBTHUD_PAGE_BAR_RPM ".tmp", text);
        }
        char text[8];
        page_runtime::first_line(NBTHUD_PAGE_BAR_RPM, text, sizeof text);
        const int now = hud::barRpm(text, hud::kBarRpmDefault);
        for (unsigned i = 0; i < unsigned(hud::kBarRpmCount); ++i)
            page.updateModel(hud_page::OptionIds::bar_rpm_tick + i, hud::barRpmAt(i) == now);
    }

    // HUD settings > Area test (area_test.hpp): any of them ticked, each a RAM file
    static void areas(bmw::PluginApp& page, unsigned job) {
        typedef hud_page::OptionIds Ids;
        if (job >= unsigned(kAreaPick)) {
            const char* const path = areaFile(job - kAreaPick);
            turn(path, access(path, F_OK) == 0);
        }
        for (unsigned i = 0; i < unsigned(Ids::area_count); ++i)
            page.updateModel(Ids::area_tick + i, access(areaFile(i), F_OK) == 0);
        static const char* const lines[Ids::area_lines] = {
            "Parked, engine running, no route,",
            "Engine speed in HUD on. Ends with a restart."};
        for (unsigned i = 0; i < unsigned(Ids::area_lines); ++i) page.updateModel(Ids::area_line + i, lines[i]);
    }

    // HUD settings > Navigation log (nav_log.hpp): a RAM file too
    static void nav(bmw::PluginApp& page, unsigned job) {
        typedef hud_page::OptionIds Ids;
        if (job == unsigned(kNavPick)) turn(NBTHUD_PAGE_NAV, access(NBTHUD_PAGE_NAV, F_OK) == 0);
        page.updateModel(Ids::nav_tick, access(NBTHUD_PAGE_NAV, F_OK) == 0);
        static const char* const lines[Ids::nav_lines] = {
            "Only listens. Needs Engine speed in HUD on.",
            "Save the logs before a restart."};
        for (unsigned i = 0; i < unsigned(Ids::nav_lines); ++i) page.updateModel(Ids::nav_line + i, lines[i]);
    }

    static char gearDesign() {
        char text[4];
        return page_runtime::first_line(NBTHUD_PAGE_GEAR, text, sizeof text) && text[0] >= 'A' && text[0] <= 'D' ? text[0] : 0;
    }

    // HUD settings > About, under the title "About NBT HUD": one thing a line, each within the 46 characters iDrive shows
    static void about(bmw::PluginApp& page) {
        char version[160];
        page_runtime::version_line(NBTHUD_PAGE_HOME "/version", NBTHUD_PAGE_HOME "/build-id", version, sizeof version);
        const char* const lines[hud_page::OptionIds::about_lines] = {
            version, page_runtime::kAuthor,
            "Credits: valinet (nbt-aacp, nbt_cluster),",
            "Kammelleon (myNBT), cosminr86 (F10 dash),",
            "bryanmishkin (supra-native-hud)",
            "GPL-3.0; MOST client PolyForm Noncommercial"};
        for (unsigned i = 0; i < unsigned(hud_page::OptionIds::about_lines); ++i)
            page.updateModel(hud_page::OptionIds::about_line + i, lines[i]);
    }
};
}
#endif
