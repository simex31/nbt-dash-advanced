// SPDX-License-Identifier: GPL-3.0-only
// Which instrument cluster the car has, and where its head-up display takes what nbt-hud writes.
//
// The recognition asks the cluster itself (docs/FINDINGS.md, "Which cluster"), one question at a time and only while
// nbt-hud may send at all:
//   1. 82/00 function 000, the function list, at 0101 and then at 0102. How its last range begins tells the kinds apart:
//      C00 a 6WA-full, C03 a 6WA-extended without a HUD, C01 a 6WA-extended with one or a 6WB
//   2. C01 only: how large area 17 is. A size is a 6WB, a refusal a 6WA-extended
//   3. 6WB only: area 17 on 82/02, the HUD's own terminal. No answer, or the cluster's own size: no HUD
//   4. 6WA-full only, while it is drawn already: area 15. 286 x 150 proves the layout (the owner's F15); a refusal proves
//      nothing, some clusters take it later
//   and the HUD's state word C01.
// A cluster that refuses transmission type 0 (error 41, or FFFF for a state word) gets everything on type 4.
//
// The values come from nbt_cluster (cluster_detect.hpp, its layouts and its 6WB code) and from the notes of the cars'
// owners; the code is nbt-hud's own. nbt-hud was tried in a car on the 6WA-full and, parked, on a 6WB.
#ifndef APPS_NBT_HUD_CLUSTER_HPP
#define APPS_NBT_HUD_CLUSTER_HPP

#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include "apps/nbt-hud/codes.hpp"
#include "apps/nbt-hud/gear.hpp"
#include "apps/nbt-hud/messages.hpp"

namespace hud {

// ---- the kinds -----------------------------------------------------------------------------------------------------

struct Cluster {
    ClusterType type;
    bool slow;                // refuses transmission type 0: everything on 4, texts in UTF-16
    bool wide;                // a 6WA-full whose area 15 said 286 x 150: its layout is proven
    Cluster(ClusterType t = kClusterUnknown, bool s = false, bool w = false) : type(t), slow(s), wide(w) {}
    // what a proven drawing holds for: another one of these has to prove itself again
    bool sameAs(const Cluster& o) const { return type == o.type && slow == o.slow; }
    // a 6WA-extended's fields are where its guidance is, in the HUD or in the cluster
    bool guidanceMoves() const { return type == k6waExtended || type == k6waFullOther; }
    // the bar and the shapes may go out without asking for an answer. That was only ever tried on a 6WA-full; on the
    // others every command asks for one, as nbt_cluster sends them
    bool startsTried() const { return type == k6waFull && !slow; }
};

// as the install folder's "cluster" file keeps it, one line
inline const char* clusterKey(ClusterType t) {
    static const char* const keys[kClusterTypes] = {"", "6wa-full", "6wa-full-other", "6wa-extended", "6wa-extended-no-hud", "6wb", "6wb-no-hud"};
    return t > kClusterUnknown && t < kClusterTypes ? keys[t] : "";
}
inline std::string clusterLine(const Cluster& c) {
    return std::string(clusterKey(c.type)) + (c.slow ? " tx4" : "") + (c.wide ? " area15" : "") + "\n";
}
// anything but a whole line of these words is no cluster: it is asked for again
inline Cluster parseCluster(const std::string& text) {
    Cluster c;
    size_t at = 0;
    for (int n = 0; at < text.size() && n < 4; ++n) {
        const size_t end = text.find_first_of(" \r\n", at);
        const std::string word = text.substr(at, end == std::string::npos ? end : end - at);
        if (n == 0) {
            for (int t = 1; t < kClusterTypes; ++t) if (word == clusterKey(ClusterType(t))) c.type = ClusterType(t);
            if (c.type == kClusterUnknown) return Cluster();
        }
        else if (word == "tx4") c.slow = true;
        else if (word == "area15") c.wide = true;
        else if (!word.empty()) return Cluster();
        if (end == std::string::npos) return Cluster();      // cut short
        at = end + 1;
    }
    return c;
}

// ---- their fields --------------------------------------------------------------------------------------------------

struct Layout {
    unsigned area, dist, unit, street, bar, drawA, drawB;   // the frame, its texts and bar, the pair drawn into
    uint8_t inst;                                           // 82/00, or 82/02 for a 6WB's HUD
    const unsigned* subs; size_t subCount;                  // frames inside the frame that have to be visible too
    bool bothCodings;                                       // numbers in UTF-16 and then in Latin-1, the street in UTF-16
    bool guidance;                                          // shows only while "route guidance active" stands
};

// A 6WA whose BMW navigation uses the colour HUD's areas (nbt_cluster.cpp kF15Hud, from SFGtoha's F15, PR 10, and
// Rainer's F11, discussion 56): the container 0x01, distance 0x10, unit 0x0D, street 0x0C, bar 0x13, the arrow pair
// 0x04 / 0x05. Distance, unit and bar show only while the sub-containers kSubs are visible.
const unsigned kSubs[] = { 0x09, 0x0A, 0x0B, 0x0F, 0x11, 0x13, 0x14 };
const size_t kSubCount = sizeof kSubs / sizeof kSubs[0];
const Layout kF15 = { 0x01, 0x10, 0x0D, 0x0C, 0x13, 0x04, 0x05, 0, kSubs, kSubCount, true, false };
// A 6WA-extended's HUD (nbt_cluster.cpp k6wa, k6waStreet, k6waWideBar): the street line has room for 18 characters
const Layout kExtended = { 0x01, 0x03, 0x04, 0x02, 0x16, 0x05, 0x06, 0, 0, 0, false, true };
// The same with the bar on 0B: a 2014 F15 made for China, which has the 6WA-full's function list
const Layout kExtendedBar0B = { 0x01, 0x03, 0x04, 0x02, 0x0B, 0x05, 0x06, 0, 0, 0, false, true };
// A 6WB's HUD (nbt_cluster.cpp kArea, kDist, kUnit, kStreet, kBar, kDraw and kOther, sent to 82/02)
const Layout k6wbHud = { 0x17, 0x1B, 0x1C, 0x1A, 0x35, 0x1F, 0x20, 2, 0, 0, false, false };

inline const Layout& layoutOf(ClusterType t) {
    return t == k6waExtended ? kExtended : t == k6waFullOther ? kExtendedBar0B : t == k6wb ? k6wbHud : kF15;
}

// ---- where the layouts stand in their drawing areas ------------------------------------------------------------------

// Every layout is made for the 6WA-full's area, where a HUD shows x 24 to 144 and y 0 to 113 (sport.hpp; the dial goes to x 148,
// which the owner's F15 shows). On the others the same shapes are made smaller and moved: percent, and where 24,0 comes to
struct Fit { int percent, x, y; };
enum { kFitX0 = 24, kFitH = 113, kFitW = 124,             // the dial's right edge counts
       kPlaneW = 176, kPlaneH = 116,                      // a 6WB HUD's area 1F on an F10, until it says itself
       kFitLeast = 51 };                                  // smaller, and a line of 2 points would vanish

// 6WA-extended: its HUD's area is 184 x 94, and BMW's own pictures, scaled as its owners found right, fill x 0 to 150 of it. The
// top 6 rows are left out: clusters on transmission type 4 do not show them (nbt_cluster kSlowLower).
// 6WB: what fits in area 1F. The texts reach into its top 28 percent (nbt_cluster hudXf, seen on an F10), so that is left free
// while they are shown
inline Fit fitFor(ClusterType t, int planeW, int planeH, bool texts) {
    Fit f = {100, kFitX0, 0};
    if (t == k6waExtended || t == k6waFullOther) { f.percent = 74; f.x = 12; f.y = 6; }
    if (t == k6wb) {
        const int top = texts ? planeH * 28 / 100 : 1, high = planeH - top - (texts ? 5 : 2);
        f.percent = high * 100 / kFitH;
        if (f.percent > (planeW - 8) * 100 / kFitW) f.percent = (planeW - 8) * 100 / kFitW;
        if (f.percent > 100) f.percent = 100;
        f.x = (planeW - kFitW * f.percent / 100) / 2; f.y = top;
    }
    return f;
}
inline Shape fitted(const Shape& s, const Fit& f) {
    Shape out;
    for (size_t i = 0; i < s.size(); ++i) {
        const Point p = {f.x + ((s[i].x - kFitX0) * f.percent + 50) / 100, f.y + (s[i].y * f.percent + 50) / 100};
        if (out.empty() || out.back().x != p.x || out.back().y != p.y) out.push_back(p);
    }
    return out;
}

// ---- the cluster's answers -----------------------------------------------------------------------------------------

enum { kFunctionList = 0x000, kStateWord = 0xC01, kImageGetSize = 0xC04,
       kArea6wb = 0x17, kAreaWide = 0x15, kFullWideW = 286, kFullWideH = 150 };

// Where the last range of C00 to C0F in the function list begins, 0 when there is none. The list is packed, 12 bits a number: the
// end of the range that begins at 000, then a beginning and an end each
inline unsigned listStart(const std::vector<uint8_t>& d) {
    const size_t n = d.size() * 2 / 3;
    unsigned start = 0;
    for (size_t k = 1; k + 1 < n; k += 2) {                  // k is odd: a low half byte, then a byte
        const size_t at = k * 3 / 2;
        const unsigned v = (unsigned(d[at] & 0x0F) << 8) | d[at + 1];
        if ((v & 0xFF0) == 0xC00) start = v;
    }
    return start;
}
// [area] and the width and height; a 7-byte answer has one byte more before them (nbt_cluster, cluster_detect.hpp)
inline bool parseSize(const In& m, int& w, int& h) {
    const size_t at = m.data.size() >= 7 ? 3 : 2;
    if (m.data.size() < at + 4) return false;
    w = m.data[at] << 8 | m.data[at + 1];
    h = m.data[at + 2] << 8 | m.data[at + 3];
    return true;
}
// the code of a refusal: an ErrorAck names the area first, an Error does not. -1: no refusal
inline int refusalCode(const In& m) {
    const size_t at = m.op == kOpErrorAck ? 2 : 0;
    return (m.op == kOpErrorAck || m.op == kOpError) && m.data.size() > at ? m.data[at] : -1;
}
enum { kNoSuchBlock = 0x01, kNotNow = 0x41 };                // "not here", and "not on this transmission type"

// ---- the recognition -----------------------------------------------------------------------------------------------

inline Out question(uint16_t to, uint16_t fkt, uint8_t inst, unsigned area, bool slow) {
    Out m;
    m.dst = to; m.fblock = kTerminal; m.inst = inst; m.fkt = fkt; m.varTag = 1;
    m.op = fkt == kImageGetSize ? kOpStartResultAck : kOpGet;
    m.tx = slow ? 4 : 0;
    if (fkt == kImageGetSize) { put16(m.data, area); m.data.push_back(1); }
    return m;
}

class Recogniser {
public:
    enum { kListWaitMs = 1000,    // the list came within 250 ms wherever it came at all
           kWaitMs = 6000,        // on type 4 the F15 took 3.2 s to refuse area 17
           kStoredMs = 1500,      // so long the cluster may take before the type of the last start has to do
           kRounds = 8,           // both addresses asked for the list, with growing pauses: about 2 minutes
           kOddLists = 3,         // the same unknown list so often: it is not a cluster that was not ready
           kTries17 = 6, kTriesHud = 3, kTriesSize = 2, kTries15 = 5, kTriesState = 3 };

    Recogniser() : stored_(), haveStored_(false), proven_(false), kept_(false), phase_(kIdle), known_(false), gaveUp_(false),
                   type_(kClusterUnknown), list_(0), slow_(false), fast_(false), wide_(false), ownW_(0), ownH_(0), planeW_(0),
                   planeH_(0), pair_(false), startedMs_(-1), nextMs_(0), askedMs_(-1), next15Ms_(0), open_(false), round_(0), odd_(0),
                   second_(false), silent_(0), refusedAck_(0), refusedError_(0), tries15_(0), wide15Done_(true),
                   stateWanted_(false), stateTried_(false), gets4_(false), probed_(false), stateTries_(0) {}

    // stored: the type of an earlier start, if there is one. proven: this install has drawn for 2 minutes once; without a
    // stored type that was on a 6WA-full, as any other is stored before it is drawn
    void remember(const Cluster& stored, bool proven) {
        stored_ = stored; haveStored_ = stored.type != kClusterUnknown; proven_ = proven;
        slow_ = haveStored_ && stored.slow;
    }
    // from the first question on. The type found in this run is kept until an answer says otherwise
    void begin() {
        if (known_) { stored_ = cluster(); haveStored_ = true; kept_ = true; } else kept_ = false;
        phase_ = kList; known_ = gaveUp_ = false; list_ = 0; startedMs_ = -1; nextMs_ = 0; open_ = false;
        round_ = odd_ = 0; second_ = false; silent_ = refusedAck_ = refusedError_ = 0; tries15_ = 0; wide15Done_ = true;
        stateWanted_ = stateTried_ = probed_ = false; stateTries_ = 0; next15Ms_ = 0;
    }
    bool looked() const { return startedMs_ >= 0; }       // a question went out since begin()

    // the type to draw for now. False: not known yet, or not at all (gaveUp)
    bool usable(long long now, Cluster& c) const {
        if (known_) { c = cluster(); return true; }
        if (startedMs_ < 0 || (!kept_ && !gaveUp_ && now - startedMs_ < kStoredMs)) return false;
        if (haveStored_) {
            if (!fits(stored_.type)) return false;
            c = stored_; c.slow = c.slow || slow_;
            return true;
        }
        if (!proven_ || list_) return false;
        c = Cluster(k6waFull, slow_);
        return true;
    }
    bool known() const { return known_; }                 // answered in this run
    bool gaveUp() const { return gaveUp_; }
    Cluster cluster() const { return Cluster(type_, slow_, type_ == k6waFull && wide_); }
    // whether the type may be written down: a 6WA-full's only once area 15 was asked for, so that it is written once
    bool settled() const { return known_ && wide15Done_; }
    int tries15() const { return tries15_; }
    bool planeSize(int& w, int& h) const { if (!planeW_) return false; w = planeW_; h = planeH_; return true; }
    bool planePair() const { return pair_; }              // areas 1F and 20 are the same size
    bool fastWorks() const { return fast_; }              // it carried out or judged a command on type 0

    bool slow() const { return slow_; }
    void setFast() { slow_ = false; }

    // the 6WA-full's own fields are refused and the 6WA-extended's are tried (App::otherFields)
    void setOther() { type_ = k6waFullOther; known_ = wide15Done_ = true; }
    // refused on type 0, or FFFF for a state word
    void setSlow() { if (slow_) return; slow_ = true; open_ = false; nextMs_ = 0; }
    // the HUD's state word is wanted once more
    void wantState() { stateWanted_ = true; stateTries_ = 0; if (!open_ && phase_ == kReady) nextMs_ = 0; }
    bool stateOpen() const { return open_ && asked_.fkt == kStateWord; }

    // one question when it is time for one. sure: an address has answered before
    bool step(long long now, uint16_t kombi, bool sure, Out& out, Log& log) {
        if (phase_ == kIdle) return false;
        if (startedMs_ < 0) startedMs_ = nextMs_ = now;
        if (open_) {
            if (now - askedMs_ < (asked_.fkt == kFunctionList && !asked_.tx ? int(kListWaitMs) : int(kWaitMs))) return false;
            open_ = false;
            silence(now, sure, log);
        }
        if (now < nextMs_) return false;
        switch (phase_) {
            case kList:
                asked_ = question(sure || !second_ ? kombi : uint16_t(kombi == kKombiUsual ? kKombiUsual + 1 : kKombiUsual),
                                  kFunctionList, 0, 0, slow_);
                break;
            // nothing came of it on type 0: the state word tells whether this cluster takes that type at all
            case kSize17: asked_ = silent_ == 1 && !slow_ && !stateTried_ ? question(kombi, kStateWord, 0, 0, false)
                                                                           : question(kombi, kImageGetSize, 0, kArea6wb, slow_); break;
            case kHud17: asked_ = question(kombi, kImageGetSize, k6wbHud.inst, kArea6wb, slow_); break;
            case kPlaneA: asked_ = question(kombi, kImageGetSize, k6wbHud.inst, k6wbHud.drawA, slow_); break;
            case kPlaneB: asked_ = question(kombi, kImageGetSize, k6wbHud.inst, k6wbHud.drawB, slow_); break;
            case kReady:
                if (!wide15Done_ && now >= next15Ms_ && !(tries15_ && stateWanted_)) asked_ = question(kombi, kImageGetSize, 0, kAreaWide, slow_);
                else if (stateWanted_) asked_ = question(kombi, kStateWord, layoutOf(type_).inst, 0, slow_);
                else return false;
                break;
            default: return false;
        }
        if (asked_.fkt == kStateWord) stateTried_ = true;
        // type 0 first in every start, whatever the last one found. What is only asked for came on type 0 from those clusters too
        if (asked_.fkt != kImageGetSize) asked_.tx = gets4_ ? 4 : 0;
        else if (!probed_) { asked_.tx = 0; probed_ = true; }
        out = asked_; open_ = true; askedMs_ = now;
        return true;
    }

    // one message of FBlock 0x82 from anyone
    void take(const In& m, long long now, Log& log) {
        if (phase_ == kIdle || m.fblock != kTerminal || (m.src & 0xFF00u) != 0x0100u) return;
        if (m.fkt == kFunctionList) { takeList(m, now, log); return; }
        if (!open_ || m.src != asked_.dst || m.inst != asked_.inst || m.fkt != asked_.fkt) return;
        // the same answer comes once for every receiver. Its copies name the area; those of an Error do not, and are over
        // before the next question goes out (500 ms at least). The state word's question has no area to compare
        if (asked_.fkt == kImageGetSize) {
            if (m.op == kOpErrorAck && (m.data.size() < 2 || m.data[0] != asked_.data[0] || m.data[1] != asked_.data[1])) return;
            if (m.op == kOpResultAck && (m.data.size() < 2 || m.data[1] != asked_.data[1])) return;
        }
        const int code = refusalCode(m);
        if (code == kNotNow && asked_.tx == 0) {
            if (!slow_) log.line("the cluster refuses transmission type 0 (error 41): everything on type 4 from here on");
            slow_ = true; open_ = false; nextMs_ = now;
            if (m.fkt == kStateWord) gets4_ = true;          // on type 4 next, or it would be asked and refused without a pause
            return;
        }
        if (m.fkt == kStateWord) {
            if (m.op != kOpStatus && code < 0) return;
            open_ = false; stateWanted_ = false; nextMs_ = now;
            return;                                          // what it says is the Terminal's business
        }
        if (m.op != kOpResultAck && code < 0) return;        // ProcessingAck and the like: no answer yet
        open_ = false; nextMs_ = now;
        if (asked_.tx == 0) { fast_ = true; slow_ = false; }
        int w = 0, h = 0;
        const bool sized = m.op == kOpResultAck && parseSize(m, w, h) && w > 0 && h > 0;
        if (m.op == kOpErrorAck) ++refusedAck_; else if (m.op == kOpError) ++refusedError_;
        switch (phase_) {
            case kSize17:
                silent_ = 0;
                if (sized) { ownW_ = w; ownH_ = h; say(log, "cluster: area 17 is %d x %d, a 6WB", w, h); go(kHud17); }
                // an Error comes at once and is meant so, an ErrorAck may be another answer a little later
                else if (refusedError_ >= 2 || refusedAck_ + refusedError_ >= 3) {
                    if (haveStored_ && stored_.type == k6wb && refusedError_ < 2) decide(k6wb, log, "area 17 refused, a 6WB at the last start");
                    else decide(k6waExtended, log, "area 17 refused");
                }
                else nextMs_ = now + (m.op == kOpError ? 500 : 2000 * (refusedAck_ + refusedError_));
                break;
            case kHud17:
                silent_ = 0;
                if (sized && (w != ownW_ || h != ownH_)) { say(log, "cluster: the HUD's own area 17 is %d x %d", w, h); go(kPlaneA); }
                else if (sized) decide(k6wbNoHud, log, "82/02 answers with the cluster's own size");
                else if (refusedError_ + refusedAck_ >= int(kTriesHud)) decide(k6wbNoHud, log, "82/02 refuses area 17");
                else nextMs_ = now + 3000;
                break;
            case kPlaneA:
                if (sized) { planeW_ = w; planeH_ = h; say(log, "cluster: the HUD's drawing area 1F is %d x %d", w, h); }
                go(kPlaneB);
                break;
            case kPlaneB:
                pair_ = sized && w == planeW_ && h == planeH_;
                decide(k6wb, log, pair_ ? "with 1F and 20 to draw into" : "with 1F alone to draw into");
                break;
            case kReady:
                ++tries15_;
                if (sized) {
                    say(log, "cluster: area 15 is %d x %d", w, h);
                    wide_ = w == kFullWideW && h == kFullWideH;
                }
                // one refusal is not a no; but none of them holds anything up
                if (sized || tries15_ >= int(kTries15)) wide15Done_ = true;
                else next15Ms_ = now + 10000;
                break;
            default: break;
        }
    }

private:
    enum Phase { kIdle, kList, kSize17, kHud17, kPlaneA, kPlaneB, kReady };

    static void say(Log& log, const char* format, int w, int h) { char b[96]; snprintf(b, sizeof b, format, w, h); log.line(b); }
    void go(Phase p) { phase_ = p; silent_ = refusedAck_ = refusedError_ = 0; }

    // could a cluster with this list be of that type?
    bool fits(ClusterType t) const {
        switch (list_) {
            case 0: return true;                             // it said nothing yet
            case 0xC00: return t == k6waFull || t == k6waFullOther;
            case 0xC01: return t == k6waExtended || t == k6wb || t == k6wbNoHud;
            case 0xC03: return t == k6waExtendedNoHud;
            default: return false;
        }
    }
    void decide(ClusterType t, Log& log, const char* why) {
        type_ = t; known_ = true; gaveUp_ = false; go(kReady);
        char b[120];
        snprintf(b, sizeof b, "cluster recognised: %s%s (%s)", clusterKey(t), slow_ ? ", on transmission type 4" : "", why);
        log.line(b);
        wide_ = haveStored_ && stored_.type == k6waFull && stored_.wide;
        wide15Done_ = t != k6waFull || (wide_ && !slow_);
        stateWanted_ = hasHud(t); stateTries_ = 0;
    }
    void takeList(const In& m, long long now, Log& log) {
        if (phase_ != kList || m.inst != 0) return;
        const int code = refusalCode(m);
        if (code >= 0 && open_ && m.src == asked_.dst) {     // an instrument without this block: the next address, at once
            if (code == kNotNow && !gets4_) { gets4_ = true; setSlow(); open_ = false; nextMs_ = now; return; }
            open_ = false;
            silence(now, false, log);
            return;
        }
        if (m.op != kOpStatus) return;
        const unsigned start = listStart(m.data);
        const bool odd = start != 0xC00 && start != 0xC01 && start != 0xC03;
        if (odd && !open_) return;                           // the same answer for another receiver
        open_ = false; nextMs_ = now;
        if (!odd) list_ = start;
        std::string bytes = "cluster's function list from ";
        char b[16];
        snprintf(b, sizeof b, "%04X:", m.src); bytes += b;
        for (size_t i = 0; i < m.data.size() && i < 48; ++i) { snprintf(b, sizeof b, " %02X", m.data[i]); bytes += b; }
        log.line(bytes.c_str());
        if (list_ == 0xC00) {
            if (haveStored_ && stored_.type == k6waFullOther) decide(k6waFullOther, log, "the list ends in C00, its fields as at the last start");
            else decide(k6waFull, log, "the list ends in C00");
        }
        else if (list_ == 0xC03) decide(k6waExtendedNoHud, log, "the list ends in C03");
        else if (list_ == 0xC01) go(kSize17);
        else {
            // empty, cut or unknown: no answer yet. Three times the same unknown one is a cluster nobody has described: nothing is
            // tried on it, unless an earlier start knew it
            odd_ = !m.data.empty() && m.data == oddList_ ? odd_ + 1 : 1;
            oddList_ = m.data;
            if (!haveStored_ && !m.data.empty()) list_ = 1;  // not even for now
            if (odd_ < int(kOddLists)) { silence(now, true, log); return; }
            giveUp(log, "its function list has an unknown end");
        }
    }
    // no answer to the question that was open
    void silence(long long now, bool sure, Log& log) {
        static const int listPauses[kRounds] = {1000, 2000, 4000, 8000, 15000, 30000, 30000, 30000};
        static const int pauses[] = {2000, 5000, 10000, 20000, 30000};
        if (asked_.fkt == kStateWord) {
            // without the word a 6WA-extended is not drawn at all, so it is asked on and on, once a minute in the end
            ++stateTries_;
            if (phase_ == kReady && stateTries_ >= int(kTriesState) && type_ != k6waExtended) stateWanted_ = false;
            nextMs_ = phase_ != kReady ? now : now + (stateTries_ > 5 ? 60000 : pauses[stateTries_ - 1]);
            return;
        }
        ++silent_;
        switch (phase_) {
            case kList:
                if (!second_ && !sure) { second_ = true; nextMs_ = now; return; }
                second_ = false;
                nextMs_ = now + listPauses[round_];
                if (++round_ < int(kRounds)) return;
                giveUp(log, "no cluster answers at 0101 or 0102");
                return;
            case kSize17:
                if (silent_ >= int(kTries17)) giveUp(log, "no answer about area 17");
                else nextMs_ = silent_ == 1 && !slow_ ? now : now + pauses[silent_ > 5 ? 4 : silent_ - 1];
                return;
            case kHud17:
                if (silent_ + refusedAck_ + refusedError_ < int(kTriesHud)) { nextMs_ = now + (silent_ == 1 ? 3000 : 7000); return; }
                if (haveStored_ && stored_.type == k6wb) decide(k6wb, log, "82/02 silent, a HUD at the last start");
                else decide(k6wbNoHud, log, "82/02 does not answer");
                return;
            case kPlaneA: case kPlaneB:
                if (silent_ < int(kTriesSize)) return;
                if (phase_ == kPlaneA) { log.line("cluster: no size of the HUD's drawing area, taken for 176 x 116"); go(kPlaneB); }
                else { pair_ = false; decide(k6wb, log, "with 1F alone to draw into"); }
                return;
            case kReady:
                ++tries15_; nextMs_ = now; next15Ms_ = now + 10000;
                if (tries15_ >= int(kTries15)) wide15Done_ = true;
                return;
            default: return;
        }
    }
    void giveUp(Log& log, const char* why) {
        gaveUp_ = true; phase_ = kIdle;
        char b[120];
        snprintf(b, sizeof b, "cluster not recognised: %s", why);
        log.line(b);
    }

    Cluster stored_;
    bool haveStored_, proven_, kept_;
    Phase phase_;
    bool known_, gaveUp_;
    ClusterType type_;
    unsigned list_;                          // listStart(), 1 for an unknown one, 0 not heard
    bool slow_, fast_, wide_;
    int ownW_, ownH_, planeW_, planeH_;
    bool pair_;
    long long startedMs_, nextMs_, askedMs_, next15Ms_;
    bool open_;                              // asked_ waits for its answer
    Out asked_;
    int round_, odd_;
    std::vector<uint8_t> oddList_;           // the last list that made no sense, and how often it came
    bool second_;                            // this round asks the second address
    int silent_, refusedAck_, refusedError_; // in this phase
    int tries15_;
    bool wide15Done_;
    bool stateWanted_, stateTried_;
    bool gets4_;                             // not even a question on type 0
    bool probed_;                            // a command went out on type 0 in this run
    int stateTries_;
};

}
#endif
