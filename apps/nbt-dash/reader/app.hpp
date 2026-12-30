// SPDX-License-Identifier: GPL-3.0-only
// The head-unit reader's loop, without anything QNX: the same code runs on the head unit (main.cpp with the MOST
// link) and on a PC against the pretend cars (tests/test_reader_app.cpp). One call to step() does a few
// milliseconds of work and never blocks.
//
//   1. waits for a fresh want file from the visible page (core/demand.hpp); leaves 10 s after the page stops asking
//   2. registers on the tunnel and asks the engine and gearbox units who they are (22 F150), picks their value
//      files (car.cfg, then profiles' index.cfg, then the generic files) and writes the car record
//   3. reads the dashboard values the page asks for and a fault scan when the page raises the scan id
//   4. when no unit answers at all (the page was opened before the ignition came on), rests 15 s and goes back to 2,
//      for as long as the page asks; when only a part answers, twice more (one unit can wake before the other) (myNBT 1.3.3 fixed the same: such a page stayed empty until it was opened again)
//
// The probe (--probe, the installer's "probe"): the first read in a car, run once over SSH with no page. It needs
// no want file, asks who the units are, reads every value of their files once and makes one fault scan, logs every
// frame to its own capped log (the one place frames are logged), and leaves; at most 60 s. iDrive down or a kill
// file stops it as always.
//
// Resource rules from the other projects (docs/FINDINGS.md), so it can run for a whole drive:
//   - RAM files are tiny and replaced whole (write a temp file, rename); nothing grows
//   - the log is capped (core/logfile.hpp) and gets no line per frame: start, identity, the first reading of each
//     value (or the first time it gave none, and why), scans, errors and one counters line every 60 s while it reads
//   - the want file is read at most every 100 ms, the kill files every second; files are opened, read and closed
//     at once, so no descriptor stays open except the shared lock
//   - the two Readers and their profiles are members: no allocation per request beyond the request bytes
//   - a fault scan runs only for a scan id that the fault screen asked for: the page sends 0 on the dashboard, and a 0
//     never changes the scan the reader was last asked for, so a new reader does not scan on its own
//   - the MOST server version: 4.3, which 4.3 and 4.4 servers both take (core/most_version.hpp); when the registration
//     is never answered, the next start tries the next lower minor version, kept in /fs/ram3/nbtdash-most-minor;
//     NBT_MOST_MINOR in the environment always wins
//   - kill files: this app's, nbt-aacp's and BimmerConnect Lite's; iDrive-down markers: nbt-aacp's and Lite's
#ifndef APPS_NBT_DASH_READER_APP_HPP
#define APPS_NBT_DASH_READER_APP_HPP

#include "apps/nbt-dash/reader/link.hpp"
#include "core/demand.hpp"
#include "core/detect.hpp"
#include "core/logfile.hpp"
#include "core/most_version.hpp"
#include "core/records.hpp"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace dash {

// exit codes the page log shows
enum Exit { kExitIdle = 0, kExitUsage = 2, kExitLocal = 3, kExitLocked = 4, kExitLink = 5, kExitExchange = 6,
            kExitKilled = 7, kExitProfile = 8, kExitWant = 9, kRunning = -1 };

struct ReaderPaths {
    enum { kKillFiles = 6, kHmiDownFiles = 2 };
    std::string home, want, values, faults, car, most_minor, restart, hmi_down[kHmiDownFiles], kill[kKillFiles];
    // root: "" on the head unit; a test folder on a PC
    explicit ReaderPaths(const std::string& root = "")
        : home(root + "/var/opt/hmi/data/rw/Plugins/NbtDash"), want(root + "/fs/ram3/nbtdash-want"),
          values(root + "/fs/ram3/nbtdash-values"), faults(root + "/fs/ram3/nbtdash-faults"),
          car(root + "/fs/ram3/nbtdash-car"), most_minor(root + "/fs/ram3/nbtdash-most-minor"),
          restart(root + "/fs/ram3/nbtdash-restart") {
        hmi_down[0] = root + NBT_DASH_HMI_DOWN;
        hmi_down[1] = root + NBT_DASH_HMI_DOWN_LITE;
        static const char* const names[] = {"disable_nbtdash.txt", "disable_aacp.txt", "disable_bimmerconnectlite.txt"};
        for (unsigned n = 0; n < 3; ++n) {
            kill[2 * n] = root + "/fs/usb0/" + names[n];
            kill[2 * n + 1] = root + "/fs/usb1/" + names[n];
        }
    }
    bool hmiDown() const;
};

// a whole small file, or false (missing, unreadable, or longer than max)
inline bool readSmall(const std::string& path, size_t max, std::string& out) {
    out.clear();
    const int fd = open(path.c_str(), O_RDONLY);
    if (fd < 0) return false;
    char buf[512];
    bool ok = true;
    for (;;) {
        const ssize_t n = read(fd, buf, sizeof buf);
        if (n < 0) { if (errno == EINTR) continue; ok = false; break; }
        if (n == 0) break;
        out.append(buf, size_t(n));
        if (out.size() > max) { ok = false; break; }
    }
    close(fd);
    if (!ok) out.clear();
    return ok;
}

// replaced whole: the page never sees half a file. RAM disk: no fsync
inline bool replaceFile(const std::string& path, const std::string& text) {
    const std::string temp = path + ".new";
    const int fd = open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return false;
    const bool written = write(fd, text.data(), text.size()) == ssize_t(text.size());
    const bool closed = close(fd) == 0;
    if (!written || !closed || rename(temp.c_str(), path.c_str()) != 0) { unlink(temp.c_str()); return false; }
    return true;
}

inline bool present(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0;
}

inline bool ReaderPaths::hmiDown() const {
    for (unsigned i = 0; i < unsigned(kHmiDownFiles); ++i) if (present(hmi_down[i])) return true;
    return false;
}

// the MOST server minor version this start uses: 3 unless an earlier start that was never registered chose another one
inline int mostMinor(const std::string& path) {
    std::string text;
    if (!readSmall(path, 8, text) || text.empty() || text[0] < '0' || text[0] > '4') return kMostMinor;
    return text[0] - '0';
}

class ReaderApp {
public:
    enum Phase { kIdle, kWaitLink, kIdentify, kRead };
    enum { kWantEveryMs = 100, kKillEveryMs = 1000, kLinkWaitMs = 8000, kIdentifyMs = 8000,
           kIdentifyMaxMs = kIdentifyMs + kPendingMs, kPublishMs = 250,
           kCountersMs = 60000, kMaxWant = 64, kSendStuckMs = 5000, kProbeMs = 60000,
           kAsleepMs = 15000, kPartTries = 2 };

    // probe: the frame log of a probe run, or null for the ordinary reader
    ReaderApp(const ReaderPaths& paths, Link& link, LogFile& log, long long start_ms, LogFile* probe = 0)
        : paths_(paths), link_(link), log_(log), probe_(probe), start_ms_(start_ms), policy_(start_ms), phase_(kIdle),
          asker_(new Reader(identityProfile())), reader_(0),
          phase_ms_(0), send_ms_(0), want_ms_(-kWantEveryMs), kill_ms_(-kKillEveryMs), published_ms_(0), counters_ms_(0),
          newest_(0), logged_(0), failed_(0), scan_published_(0), scan_asked_(0), texts_missing_(false), sending_(false), sends_(0), answers_(0),
          asleep_(false), slept_(false), keep_faults_(false), part_tries_(kPartTries), asleep_ms_(0),
          verdict_(Policy::kPause) {}
    ~ReaderApp() { delete reader_; delete asker_; }

    Phase phase() const { return phase_; }
    const Reader* reader() const { return reader_; }
    unsigned sends() const { return sends_; }

    // one step; kRunning, or the exit code
    int step(long long now_ms) {
        if (now_ms - kill_ms_ >= kKillEveryMs) {
            kill_ms_ = now_ms;
            for (unsigned i = 0; i < unsigned(ReaderPaths::kKillFiles); ++i)
                if (present(paths_.kill[i])) return finish("kill file " + paths_.kill[i], kExitKilled);
            // OPTION > Settings > Developer > Restart the reader: it ends, and the page starts a new one
            if (present(paths_.restart)) {
                unlink(paths_.restart.c_str());
                return finish("restart asked in iDrive", kExitIdle);
            }
        }
        if (probe_) {
            if (now_ms - start_ms_ >= kProbeMs) return finish("probe: not finished within 60 s", kExitExchange);
            if (now_ms - want_ms_ >= kWantEveryMs) {
                want_ms_ = now_ms;
                verdict_ = paths_.hmiDown() ? Policy::kPause : Policy::kSend;
            }
            want_.mask = 0xFFFFu;
            want_.scan = 1;
        } else if (now_ms - want_ms_ >= kWantEveryMs) {
            want_ms_ = now_ms;
            std::string text;
            const bool have = readSmall(paths_.want, kMaxWant, text);
            verdict_ = policy_.check(have ? text.c_str() : 0, now_ms, paths_.hmiDown(), want_);
            if (verdict_ == Policy::kBad) return finish("want file not readable", kExitWant);
            if (verdict_ == Policy::kExit) return finish("idle: the page stopped asking", kExitIdle);
        }
        const bool may_send = verdict_ == Policy::kSend;
        if (phase_ == kIdle) {
            if (!may_send) return kRunning;
            if (!link_.start()) return finish("link: cannot start", kExitLink);
            phase_ = kWaitLink;
            phase_ms_ = now_ms;
            note("tunnel: registering");
        }
        if (const char* why = link_.failure()) return finish(std::string("link: ") + why, kExitLink);
        if (phase_ == kWaitLink) {
            if (!link_.ready()) {
                if (now_ms - phase_ms_ < kLinkWaitMs) return kRunning;
                if (!link_.registered()) {   // never registered: the next start tries the next lower version
                    const int minor = mostMinor(paths_.most_minor), next = minor > 0 ? minor - 1 : 4;
                    const char text[] = {char('0' + next), '\n', 0};
                    replaceFile(paths_.most_minor, text);
                    char line[96];
                    snprintf(line, sizeof line, "link: not registered within 8 s with MOST server 4.%d; next start 4.%d",
                             minor, next);
                    return finish(line, kExitLink);
                }
                return finish("link: no tunnel within 8 s", kExitLink);
            }
            phase_ = kIdentify;
            phase_ms_ = now_ms;
            asker_->want(3, 0);
            note("tunnel: ready; asking the engine and gearbox who they are");
        }
        Reader& active = phase_ == kIdentify ? *asker_ : *reader_;
        if (want_.scan) scan_asked_ = want_.scan;   // 0: the fault screen is not open, the last ask stands
        if (phase_ == kRead) active.want(want_.mask, scan_asked_);
        exchange(active, may_send, now_ms);
        // the DSI send can block even after its answer came (F10): the Reader may be done with the request while the
        // link still sends. Nothing else may go out then, and a send that never returns ends the run
        if (sending_ && now_ms - send_ms_ >= kSendStuckMs) return finish("link: a send did not return within 5 s", kExitExchange);
        if (!active.ok()) return finish(std::string("session ended: ") + active.error(), kExitExchange);
        if (phase_ == kIdentify) {
            const Identity engine = identify(*asker_, 0, kEngine, catalog_), gearbox = identify(*asker_, 1, kGearbox, catalog_);
            const bool done = settled(engine) && settled(gearbox) && !asker_->waiting();
            // never hand over with an identity request still out: its late answer would end the value session
            if (!may_send && !asker_->waiting()) phase_ms_ = now_ms;   // paused: nobody was asked in this time
            const long long took = now_ms - phase_ms_;
            // past kIdentifyMaxMs a send that has not returned no longer holds it up
            if (done || (!asker_->waiting() && ((took >= kIdentifyMs && !sending_) || took >= kIdentifyMaxMs))) {
                const int code = choose(engine, gearbox, now_ms);
                if (code != kRunning) return code;
            }
            return kRunning;
        }
        publish(now_ms);
        if (!probe_) watchSleepers(may_send, now_ms);
        if (probe_ && probeDone()) return finish("probe: every value tried once and one fault scan made", kExitIdle);
        return kRunning;
    }

private:
    ReaderPaths paths_;
    Link& link_;
    LogFile& log_;
    LogFile* probe_;
    long long start_ms_;
    Policy policy_;
    Phase phase_;
    Profile profile_;
    Catalog catalog_;
    Reader* asker_;
    Reader* reader_;
    long long phase_ms_, send_ms_, want_ms_, kill_ms_, published_ms_, counters_ms_, newest_;
    unsigned logged_, failed_;   // bit i: value i's first reading, or first failure, is in the log
    unsigned scan_published_, scan_asked_;
    DtcTexts texts_;
    bool texts_missing_;
    bool sending_;
    unsigned sends_, answers_;
    bool asleep_;            // no unit answered so far, and the log says so
    bool slept_;             // no unit answered at some time in this run
    bool keep_faults_;       // the fault record holds a list a unit gave: asking who they are again keeps it
    unsigned part_tries_;    // how often to ask again when only some units answer
    long long asleep_ms_;    // since when a unit is to be asked again, 0: none is
    Want want_;
    Policy::Verdict verdict_;

    ReaderApp(const ReaderApp&);
    ReaderApp& operator=(const ReaderApp&);

    void note(const std::string& text) {
        log_.line(text.c_str());
        if (probe_) probe_->line(text.c_str());
    }

    void frameLine(const char* tag, const Bytes& frame) {
        char line[LogFile::kLineMax + 1];
        int used = snprintf(line, sizeof line, "%s", tag);
        for (size_t i = 0; i < frame.size() && used + 4 < int(sizeof line); ++i)
            used += snprintf(line + used, sizeof line - used, " %02X", frame[i]);
        if (frame.size() > size_t((LogFile::kLineMax - 4) / 3)) snprintf(line + used, sizeof line - used, " ...");
        probe_->line(line);
    }

    // the probe has what it came for: each value has an answer, a refusal or a silent unit, and the scan is in
    bool probeDone() const {
        const Reader& r = *reader_;
        for (unsigned i = 0; i < profile_.value_count; ++i)
            if (!r.value(i).time_ms && !r.value(i).failures && !r.value(i).misses &&
                !r.silent(profile_.values[i].unit)) return false;
        return r.scanDone() == 1 && scan_published_ == 1 && !r.waiting();
    }

    int finish(const std::string& why, int code) {
        char line[64];
        snprintf(line, sizeof line, " (exit %d, %u requests, %u answers)", code, sends_, answers_);
        note(why + line);
        return code;
    }

    // answers in, then at most one request out, never two in flight
    void exchange(Reader& r, bool may_send, long long now_ms) {
        // the send's outcome first. On MOST the answer can come before the send returns: the Reader has then
        // finished that request already and is not told about the send any more
        if (sending_) {
            const int s = link_.sent();
            if (s != 0) {
                sending_ = false;
                if (r.waiting() && r.sending()) r.sent(s > 0, now_ms);
                else if (s < 0) { r.abort("send"); return; }
            }
        }
        Bytes frame;
        for (unsigned i = 0; i < 8 && link_.take(frame); ++i) {   // a few per step: a flood cannot stall the loop
            ++answers_;
            if (probe_) frameLine("<-", frame);
            if (frame.empty()) continue;
            const unsigned refusals = r.huRefusals();
            r.receive(&frame[0], frame.size(), now_ms);
            if (r.huRefusals() != refusals) {
                char line[160];
                snprintf(line, sizeof line, "head unit would not pass a request to unit %02X on: NRC %02X %s; %s",
                         r.huRefusedUnit(), r.lastNrc(), nrcName(r.lastNrc()),
                         r.silent(r.huRefusedUnit()) ? "unit left alone for this session" : "tried again later");
                note(line);
            }
        }
        if (!sending_ && may_send && link_.ready()) {
            const Bytes out = r.next(now_ms);
            if (!out.empty()) {
                ++sends_;
                if (probe_) frameLine("->", out);
                if (link_.send(out)) { sending_ = true; send_ms_ = now_ms; }
                else r.sent(false, now_ms);
            }
        }
        r.tick(now_ms);
    }

    // units sleep until the ignition comes on. After a rest a fresh session asks who they are: again and again while
    // nothing answers; a few times when the engine is missing, or the gearbox after a sleep, because one unit can wake
    // while the other has just been given up on. A manual car's missing gearbox alone is no reason
    void watchSleepers(bool may_send, long long now_ms) {
        const bool all = reader_->allSilent();
        const bool part = !all && part_tries_ && (reader_->silent(kEngine) || (slept_ && reader_->silent(kGearbox)));
        if (!all && !part) { asleep_ms_ = 0; return; }
        if (all) {
            if (!asleep_) note("no unit answers (ignition off?): asking again every 15 s");
            asleep_ = slept_ = true;
            part_tries_ = kPartTries;
        }
        if (!asleep_ms_) asleep_ms_ = now_ms;
        if (now_ms - asleep_ms_ < kAsleepMs || !may_send || sending_ || reader_->waiting()) return;
        if (part) {
            --part_tries_;
            note("a unit did not answer: asking again who they are");
        }
        asleep_ms_ = 0;
        scan_asked_ = want_.scan = 0;   // an open fault screen asks again with its next want; otherwise no scan
        delete reader_;
        reader_ = 0;
        delete asker_;
        asker_ = new Reader(identityProfile());
        asker_->want(3, 0);
        phase_ = kIdentify;
        phase_ms_ = now_ms;
        newest_ = 0;
    }

    int choose(const Identity& engine, const Identity& gearbox, long long now_ms) {
        if (!catalog_.load((paths_.home + "/index.cfg").c_str()))
            note("index.cfg missing or broken: generic value files");
        std::string forced_engine, forced_gearbox;
        loadCarConfig((paths_.home + "/car.cfg").c_str(), forced_engine, forced_gearbox);
        // identify() ran before the catalog was loaded for the first time: look the entries up again
        const Identity e = identify(*asker_, 0, kEngine, catalog_), g = identify(*asker_, 1, kGearbox, catalog_);
        const Identity e2 = settled(e) ? e : engine, g2 = settled(g) ? g : gearbox;
        const std::string engine_file = dash::choose(forced_engine, e2, "engine-generic.cfg");
        const std::string gearbox_file = dash::choose(forced_gearbox, g2, "gearbox-generic.cfg");
        if (!plainName(engine_file) || !plainName(gearbox_file)) return finish("bad value file name in car.cfg", kExitProfile);
        if (!profile_.load((paths_.home + "/" + engine_file).c_str()) ||
            !profile_.append((paths_.home + "/" + gearbox_file).c_str()))
            return finish("value file does not parse: " + engine_file + " + " + gearbox_file, kExitProfile);
        if (!replaceFile(paths_.car, formatIdentity(kEngine, e2, engine_file) + formatIdentity(kGearbox, g2, gearbox_file)))
            return finish("cannot write the car record", kExitLocal);
        const bool heard = asker_->answered(kEngine) || asker_->answered(kGearbox);
        if (heard) asleep_ = false;
        if (!asleep_) note("engine " + std::string(e2.entry ? e2.entry->sgbd : "unknown") + " -> " + engine_file + ", gearbox " +
             std::string(g2.entry ? g2.entry->sgbd : "unknown") + " -> " + gearbox_file);
        reader_ = new Reader(profile_);
        logged_ = failed_ = 0;
        if (e2.state == Identity::kSilent) reader_->markSilent(kEngine);
        else if (asker_->answered(kEngine)) reader_->markAnswered(kEngine);
        if (g2.state == Identity::kSilent) reader_->markSilent(kGearbox);
        else if (asker_->answered(kGearbox)) reader_->markAnswered(kGearbox);
        phase_ = kRead;
        phase_ms_ = counters_ms_ = now_ms;
        scan_published_ = reader_->scanDone();
        return replaceFile(paths_.values, formatValues(*reader_, profile_.value_count)) &&
               (keep_faults_ || replaceFile(paths_.faults, formatFaults(*reader_, profile_))) ? kRunning
                                                                            : finish("cannot write the records", kExitLocal);
    }

    // the descriptions of this scan's codes from dtc-texts.txt in the install folder (core/dtctext.hpp); read once per
    // scan, never while a request waits on it (the scan is over when this runs)
    const DtcTexts* texts(const Reader& r) {
        texts_.clear();
        for (unsigned u = 0; u < profile_.fault_count; ++u)
            for (size_t i = 0; i < r.faults(u).dtcs.size(); ++i) texts_[dtcKey(profile_.faults[u].unit, r.faults(u).dtcs[i].code)];
        if (texts_.empty()) return 0;
        if (!lookupTexts((paths_.home + "/dtc-texts.txt").c_str(), texts_) && !texts_missing_) {
            texts_missing_ = true;
            note("dtc-texts.txt missing: fault codes without descriptions");
        }
        return &texts_;
    }

    static bool plainName(const std::string& name) {
        if (name.empty() || name.size() > 60 || name[0] == '.') return false;
        for (size_t i = 0; i < name.size(); ++i) {
            const char c = name[i];
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_')) return false;
        }
        return true;
    }

    // one line per value and run, so a saved log shows what this car answers to each identifier
    void logFirsts(const Reader& r) {
        for (unsigned i = 0; i < profile_.value_count; ++i) {
            const ValueState& v = r.value(i);
            const unsigned bit = 1u << i;
            const bool read = v.time_ms && !(logged_ & bit), none = !v.time_ms && v.failures && !(failed_ & bit);
            if (!read && !none) continue;
            const ValueDef& d = profile_.values[i];
            char line[160];
            int used = snprintf(line, sizeof line, "%s: %s %02X %04X", read ? "first reading" : "no reading", d.key, d.unit, d.did);
            if (read) {
                logged_ |= bit;
                const int t = v.tenths < 0 ? -v.tenths : v.tenths;
                snprintf(line + used, sizeof line - used, " = %s%d.%d (raw %u)", v.tenths < 0 ? "-" : "", t / 10, t % 10, v.raw);
            } else {
                failed_ |= bit;
                if (v.nrc) snprintf(line + used, sizeof line - used, ", NRC %02X %s", v.nrc, nrcName(v.nrc));
                else snprintf(line + used, sizeof line - used, ", not usable (raw %u)", v.raw);
            }
            note(line);
        }
    }

    void publish(long long now_ms) {
        const Reader& r = *reader_;
        logFirsts(r);
        long long newest = 0;
        for (unsigned i = 0; i < profile_.value_count; ++i) if (r.value(i).time_ms > newest) newest = r.value(i).time_ms;
        if (newest != newest_ && now_ms - published_ms_ >= kPublishMs) {
            if (replaceFile(paths_.values, formatValues(r, profile_.value_count))) { newest_ = newest; published_ms_ = now_ms; }
        }
        if (r.scanDone() != scan_published_ && replaceFile(paths_.faults, formatFaults(r, profile_, texts(r)))) {
            scan_published_ = r.scanDone();
            keep_faults_ = false;
            for (unsigned u = 0; u < profile_.fault_count; ++u)
                if (r.faults(u).state == FaultResult::kRead) keep_faults_ = true;
            char part[96];   // one unit's; the log cuts the whole line at its own limit
            snprintf(part, sizeof part, "fault scan %u:", scan_published_);
            std::string line(part);
            for (unsigned u = 0; u < profile_.fault_count; ++u) {
                static const char* names[] = {"notread", "read", "refused", "silent", "unreachable"};
                const FaultResult& f = r.faults(u);
                snprintf(part, sizeof part, " %02X %s %u%s%s", profile_.faults[u].unit,
                         names[f.state], unsigned(f.dtcs.size()), f.state == FaultResult::kRead && !f.complete()
                         ? " incomplete" : "", f.truncated ? " more" : "");
                line += part;
                if (f.state == FaultResult::kRefused || f.state == FaultResult::kUnreachable) {
                    snprintf(part, sizeof part, " (NRC %02X %s)", f.nrc, nrcName(f.nrc));
                    line += part;
                }
            }
            note(line);
        }
        if (now_ms - counters_ms_ >= kCountersMs) {
            counters_ms_ = now_ms;
            char line[224], link[128];
            link_.counters(link, sizeof link);
            snprintf(line, sizeof line, "reading: %u requests, %u answers, %u lost, %u dropped, engine %s, gearbox %s; %s",
                     sends_, answers_, r.lost(), r.ignored(), r.silent(kEngine) ? "silent" : "ok", r.silent(kGearbox) ? "silent" : "ok",
                     link);
            note(line);
        }
    }
};

}

#endif
