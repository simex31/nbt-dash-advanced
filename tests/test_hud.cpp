// SPDX-License-Identifier: GPL-3.0-only
// PC tests of nbt-hud's logic (apps/nbt-hud/hud.hpp): a pretend car's Vehicle block and cluster, every command checked
// byte for byte against nbt_cluster's formats. Run by tools/run_tests.sh.
#include "apps/nbt-hud/hud.hpp"
#include "apps/nbt-hud/nav_log.hpp"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string>
#include <utility>
#include <vector>

namespace {

int g_checks = 0, g_failed = 0;
#define CHECK(c) do { ++g_checks; if (!(c)) { ++g_failed; printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

struct Lines : hud::Log {
    std::vector<std::string> v;
    void line(const char* t) { v.push_back(t); }
    bool has(const char* part) const {
        for (size_t i = 0; i < v.size(); ++i) if (v[i].find(part) != std::string::npos) return true;
        return false;
    }
};

struct Sent : hud::Sink {
    std::vector<hud::Out> v;
    void send(const hud::Out& m) { v.push_back(m); }
    size_t count(uint8_t fblock, uint16_t fkt) const {
        size_t n = 0;
        for (size_t i = 0; i < v.size(); ++i) if (v[i].fblock == fblock && v[i].fkt == fkt) ++n;
        return n;
    }
    // the last command of fkt into area, -1 when none
    int last(uint16_t fkt, unsigned area) const {
        for (size_t i = v.size(); i-- > 0;)
            if (v[i].fblock == hud::kTerminal && v[i].fkt == fkt && v[i].data.size() >= 2 &&
                unsigned((v[i].data[0] << 8) | v[i].data[1]) == area) return int(i);
        return -1;
    }
    std::string latin1(unsigned area) const {      // the last Latin-1 text into area
        for (size_t i = v.size(); i-- > 0;) {
            const hud::Out& m = v[i];
            if (m.fkt == 0x210 && m.data.size() >= 4 && unsigned((m.data[0] << 8) | m.data[1]) == area && m.data[2] == 1)
                return std::string(m.data.begin() + 3, m.data.end() - 1);
        }
        return "?";
    }
    std::string street() const {                   // the last text on the street line, UTF-16 only
        const int i = last(0x210, hud::kF15.street);
        std::string s;
        for (size_t k = 4; i >= 0 && k + 2 < v[i].data.size(); k += 2) s += char(v[i].data[k]);
        return i < 0 ? "?" : s;
    }
    int barValue() const {
        const int i = last(0x227, hud::kF15.bar);
        return i < 0 ? -1 : (v[i].data[4] << 8) | v[i].data[5];
    }
};

hud::In status(uint16_t fkt, uint16_t dst, const std::vector<uint8_t>& data, uint16_t src = 0x3002) {
    hud::In m;
    m.src = src; m.dst = dst; m.fblock = hud::kVehicle; m.inst = 0; m.fkt = fkt; m.op = hud::kOpStatus; m.data = data;
    return m;
}
hud::In rpm(int value, uint16_t dst = 0x200C) {
    std::vector<uint8_t> d;
    d.push_back(uint8_t((value * 4) >> 8)); d.push_back(uint8_t(value * 4));
    return status(hud::kEngineSpeed2, dst, d);
}
// the cluster's answer to a command (its first two bytes are the area; a polygon's also names the item)
hud::In answer(const hud::Out& c, uint8_t op = hud::kOpResultAck) {
    hud::In m;
    m.src = c.dst; m.dst = 0x2033; m.fblock = c.fblock; m.inst = 0; m.fkt = c.fkt; m.op = op;
    const size_t part = c.fkt == 0x21D ? 4 : 2;
    m.data.assign(c.data.begin(), c.data.begin() + (c.data.size() < part ? c.data.size() : part));
    return m;
}
hud::In foreign(uint16_t fkt, unsigned area) {
    hud::In m;
    m.src = 0x0101; m.dst = 0x2033; m.fblock = hud::kTerminal; m.inst = 0; m.fkt = fkt; m.op = hud::kOpResultAck;
    static unsigned item = 0x80;                      // each of iDrive's polygons is an item of its own
    hud::put16(m.data, area); hud::put16(m.data, item++);
    return m;
}

hud::Options drawing() { hud::Options o; o.draw = true; return o; }
hud::World up() { hud::World w; w.linkUp = true; return w; }

// a car at idle: rpm every 100 ms, to two receivers (each Status comes once per receiver), and the wheels
void idle(hud::App& a, long long& t, long long until, int value, const hud::World& w, Sent* answerFrom = 0) {
    size_t answered = answerFrom ? answerFrom->v.size() : 0;
    for (; t < until; t += 20) {
        if (t % 100 == 0) {
            a.take(rpm(value), t); a.take(rpm(value, 0x2021), t);
            std::vector<uint8_t> wheels(10, 0x11);
            a.take(status(0xCA1, 0x200C, wheels), t);
        }
        a.step(w, t);
        if (answerFrom) for (; answered < answerFrom->v.size(); ++answered)
            if (answerFrom->v[answered].fblock == hud::kTerminal && answerFrom->v[answered].op != hud::kOpStart) a.take(answer(answerFrom->v[answered]), t + 5);
    }
}

void decoding() {
    int r = -1;
    const uint8_t idleBytes[] = {0x0C, 0xB0};
    CHECK(hud::decodeRpm(idleBytes, 2, r) && r == 812);
    const uint8_t unknown[] = {0xFF, 0xFF};
    CHECK(!hud::decodeRpm(unknown, 2, r));
    CHECK(!hud::decodeRpm(idleBytes, 1, r));
    const uint8_t tooHigh[] = {0xC0, 0x00};          // 12288 rpm
    CHECK(!hud::decodeRpm(tooHigh, 2, r));
    CHECK(hud::rpmText(812) == "810" && hud::rpmText(2346) == "2350" && hud::rpmText(0) == "0");
    CHECK(hud::barValue(2500, 5000) == 127 && hud::barValue(6000, 5000) == 255 && hud::barValue(0, 5000) == 0);
}

void options() {
    hud::Options o;
    std::string why;
    char a0[] = "nbt_hud", a1[] = "--draw", a2[] = "--max-rpm", a3[] = "4500", a4[] = "--minutes", a5[] = "10";
    char* ok[] = {a0, a1, a2, a3, a4, a5};
    CHECK(hud::parseOptions(6, ok, o, why) && o.draw && o.maxRpm == 4500 && o.minutes == 10 && !o.getRpm);
    hud::Options p;
    char b1[] = "--guidance-active";
    char* lonely[] = {a0, b1};
    CHECK(hud::parseOptions(2, lonely, p, why) && p.guidanceActive && !p.draw);   // waits for the draw switch
    char c1[] = "--minutes", c2[] = "999";
    char* tooLong[] = {a0, c1, c2};
    hud::Options q;
    CHECK(!hud::parseOptions(3, tooLong, q, why));
    char d1[] = "--frobnicate";
    char* unknown[] = {a0, d1};
    hud::Options r;
    CHECK(!hud::parseOptions(2, unknown, r, why) && why.find("unknown") != std::string::npos);
    // the installed service's options file
    hud::Options f;
    CHECK(hud::parseOptionLine("--get-rpm  --max-rpm 4500\n", f, why) && f.getRpm && f.maxRpm == 4500 && !f.draw);
    hud::Options g;
    CHECK(!hud::parseOptionLine("--draw", g, why) && !g.draw);      // the draw file switches that
    CHECK(!hud::parseOptionLine("--minutes 5", g, why));
    hud::Options h;
    CHECK(hud::parseOptionLine("", h, why) && h.maxRpm == 6000);
}

void drawSwitch() {
    Lines log; Sent out;
    hud::App a(hud::Options(), out, log);
    long long t = 0;
    idle(a, t, 1000, 812, up(), &out);
    CHECK(out.v.empty() && a.code() == hud::kCodeListening);
    a.setDraw(true);
    idle(a, t, 2000, 812, up(), &out);
    CHECK(a.state() == hud::App::kDrawing && a.code() == hud::kCodeDrawing && out.latin1(hud::kF15.dist) == "810");
    CHECK(a.status(t).compare(0, 7, "code=3 ") == 0);
    a.setDraw(false);
    idle(a, t, 2100, 812, up(), &out);
    CHECK(a.state() == hud::App::kListening && out.last(0x204, hud::kF15.area) == int(out.v.size()) - 1);
    CHECK(log.has("HUD rpm switched off") && log.has("HUD fields hidden"));
    const size_t quiet = out.v.size();
    idle(a, t, 5000, 812, up(), &out);
    CHECK(out.v.size() == quiet);
    hud::World nav = up(); nav.navActive = true;
    a.setDraw(true);
    idle(a, t, 5200, 812, nav, &out);
    CHECK(a.code() == hud::kCodePhone);
    // just switched on, the service listens first: nothing is sent, the page says "Starting"
    Lines log2; Sent out2;
    hud::App b(hud::Options(), out2, log2);
    long long u = 0;
    hud::World off; off.listening = false;             // as the service while off: no link, no messages, no summaries
    for (; u < 60000; u += 200) b.step(off, u);
    CHECK(out2.v.empty() && b.code() == hud::kCodeListening && !log2.has("05/00 in"));
    hud::World first = up(); first.settling = true;
    b.setDraw(true);
    idle(b, u, u + 2900, 812, first, &out2);
    CHECK(out2.v.empty() && b.code() == hud::kCodeStarting);
    idle(b, u, u + 1000, 812, up(), &out2);
    CHECK(b.state() == hud::App::kDrawing && !out2.v.empty());
}

void listenOnly() {
    Lines log; Sent out;
    hud::App a(hud::Options(), out, log);
    long long t = 0;
    idle(a, t, 30000, 812, up());
    CHECK(out.v.empty());                             // listening sends nothing at all
    CHECK(a.feed().rpm() == 812 && a.feed().kinds() == 2);
    CHECK(log.has("05/00 CD0 first heard: from 3002 to 200C, 2 bytes: 0C B0 (EngineSpeed2)"));
    CHECK(log.has("EngineSpeed2 100 (10.0/s) rpm 812..812"));   // counted once, not once per receiver
    CHECK(log.has("CA1 10.0/s"));
    CHECK(a.status(t).find("state=off") != std::string::npos);
}

void noEngineSpeed() {
    Lines log; Sent out;
    hud::App a(drawing(), out, log);
    long long t = 0;
    for (; t < 12000; t += 20) {
        if (t % 100 == 0) a.take(status(0xCA1, 0x200C, std::vector<uint8_t>(10, 1)), t);
        a.step(up(), t);
    }
    CHECK(out.v.empty());                             // no rpm: nothing drawn
    CHECK(log.has("no EngineSpeed2"));
    CHECK(log.has("HUD aside: no rpm heard yet"));
}

void drawsTheRpm() {
    Lines log; Sent out;
    hud::App a(drawing(), out, log);
    long long t = 0;
    idle(a, t, 1000, 812, up(), &out);
    CHECK(a.state() == hud::App::kDrawing);
    CHECK(out.latin1(hud::kF15.dist) == "810");
    CHECK(out.latin1(hud::kF15.unit) == "rpm");
    CHECK(out.barValue() == 812 * 255 / 6000);
    // every command a StartResultAck on transmission type 0 to the cluster's 82/00, as nbt_cluster sends them
    bool allLikeNbtCluster = true;
    for (size_t i = 0; i < out.v.size(); ++i) {
        const hud::Out& m = out.v[i];
        if (m.fblock != hud::kTerminal || m.inst != 0 || m.op != (m.fkt == 0x227 ? hud::kOpStart : hud::kOpStartResultAck) || m.tx != 0 || m.varTag != 1 ||
            m.dst != 0x0101) allLikeNbtCluster = false;
    }
    CHECK(allLikeNbtCluster);
    // the containers the colour HUD needs are visible, the number shows in UTF-16 too
    const int sub = out.last(0x204, 0x13);
    CHECK(sub >= 0 && out.v[sub].data[2] == 1);
    const int u16 = out.last(0x210, hud::kF15.dist);
    CHECK(u16 >= 0);
    bool hasUtf16 = false;
    for (size_t i = 0; i < out.v.size(); ++i) {
        const hud::Out& m = out.v[i];
        if (m.fkt == 0x210 && m.data.size() == 3 + 6 + 2 && m.data[1] == hud::kF15.dist && m.data[2] == 0 &&
            m.data[3] == 0 && m.data[4] == '8' && m.data[6] == '1' && m.data[8] == '0') hasUtf16 = true;
    }
    CHECK(hasUtf16);
    CHECK(out.count(hud::kNavStd, 0x276) == 0);       // no route guidance signal without --guidance-active
    // our own answers are not someone else drawing
    CHECK(a.terminal().foreign() == 0 && a.terminal().acks() > 0);
    // revving: the number follows, at most every 200 ms
    const size_t before = out.count(hud::kTerminal, 0x210);
    for (int i = 0; i < 50; ++i, t += 20) { a.take(rpm(1000 + i * 40), t); a.step(up(), t); }
    const size_t texts = (out.count(hud::kTerminal, 0x210) - before) / 2;
    CHECK(texts >= 4 && texts <= 6);
    bool recent = false;                              // one of the last values, as the 200 ms allow
    for (int i = 40; i < 50; ++i) if (out.latin1(hud::kF15.dist) == hud::rpmText(1000 + i * 40)) recent = true;
    CHECK(recent);
}

void stepsAside() {
    Lines log; Sent out;
    hud::App a(drawing(), out, log);
    long long t = 0;
    idle(a, t, 1000, 812, up(), &out);
    // the phone starts guiding: quiet at once; nobody draws for 3 s: our fields go, then nothing until it ends
    hud::World nav = up(); nav.navActive = true;
    const size_t drawn = out.v.size();
    idle(a, t, 1100, 812, nav, &out);
    CHECK(a.state() == hud::App::kAside && std::string(a.why()) == "the phone guides");
    idle(a, t, 3900, 1500, nav, &out);
    CHECK(out.v.size() == drawn);
    idle(a, t, 4100, 812, nav, &out);
    const int area = out.last(0x204, hud::kF15.area);
    CHECK(area >= 0 && out.v[area].data[2] == 0 && area == int(out.v.size()) - 1);   // the container hidden last
    CHECK(out.latin1(hud::kF15.dist) == "" && out.barValue() == 0);
    const size_t quiet = out.v.size();
    idle(a, t, 20000, 812, nav, &out);
    CHECK(out.v.size() == quiet);
    // the route gone for 4 s and back: nothing of ours in between
    idle(a, t, 24000, 812, up(), &out);
    CHECK(out.v.size() == quiet && a.code() == hud::kCodePhone);
    idle(a, t, 26000, 812, nav, &out);
    idle(a, t, 30900, 812, up(), &out);
    CHECK(out.v.size() == quiet);
    idle(a, t, 31500, 812, up(), &out);               // 5 s after its end the rpm is back
    CHECK(a.state() == hud::App::kDrawing && out.latin1(hud::kF15.dist) == "810");
}

// nbt_cluster draws its arrows into the same fields and makes them visible only once: a hide of ours would take them away
void handsOver() {
    hud::World nav = up(); nav.navActive = true;
    {   // it drew before we noticed the route: nothing of ours is sent any more
        Lines log; Sent out;
        hud::App a(drawing(), out, log);
        long long t = 0;
        idle(a, t, 1000, 812, up(), &out);
        const size_t drawn = out.v.size();
        a.take(foreign(0x21D, 0x04), t); a.take(foreign(0x20E, 0x04), t + 10);
        t += 20;
        idle(a, t, 9000, 812, nav, &out);
        CHECK(out.v.size() == drawn && a.code() == hud::kCodePhone && log.has("HUD fields left to who draws now"));
        for (int i = 0; i < 6; ++i) a.take(foreign(0x21D, 0x04), t + i);
        idle(a, t, 10000, 812, nav, &out);
        idle(a, t, 14900, 812, up(), &out);
        CHECK(out.v.size() == drawn);
        idle(a, t, 15500, 812, up(), &out);           // 5 s after the route, not 20 s after its last arrow
        CHECK(a.state() == hud::App::kDrawing && out.v.size() > drawn);
    }
    {   // it draws 2 s after the route began
        Lines log; Sent out;
        hud::App a(drawing(), out, log);
        long long t = 0;
        idle(a, t, 1000, 812, up(), &out);
        const size_t drawn = out.v.size();
        idle(a, t, 3000, 812, nav, &out);
        a.take(foreign(0x21D, 0x04), t); a.take(foreign(0x20E, 0x04), t + 10);
        idle(a, t, 9000, 812, nav, &out);
        CHECK(out.v.size() == drawn);
    }
    {   // one stray result is nobody drawing: hidden after 3 s
        Lines log; Sent out;
        hud::App a(drawing(), out, log);
        long long t = 0;
        idle(a, t, 1000, 812, up(), &out);
        a.take(foreign(0x21D, 0x04), t);
        idle(a, t, 4100, 812, nav, &out);
        CHECK(log.has("HUD fields hidden") && out.barValue() == 0);
    }
    {   // switched off just as it drew
        Lines log; Sent out;
        hud::App a(drawing(), out, log);
        long long t = 0;
        idle(a, t, 1000, 812, up(), &out);
        idle(a, t, 2000, 812, nav, &out);
        const size_t drawn = out.v.size();
        a.take(foreign(0x21D, 0x04), t); a.take(foreign(0x20E, 0x04), t + 10);
        a.setDraw(false);
        idle(a, t, 5000, 812, nav, &out);
        CHECK(out.v.size() == drawn && a.state() == hud::App::kListening);
    }
}

// "Route start" for the rpm, only while nbt_cluster surely waits for our bar (it sends a street name once)
void routeStart() {
    hud::World nav = up(); nav.navActive = true;
    for (int kind = 0; kind < 5; ++kind) {
        Lines log; Sent out;
        hud::Options o = drawing();
        o.barAck = kind != 4;                         // kind 4: no confirmations, so nbt_cluster does not wait
        hud::App a(o, out, log);
        long long t = 0;
        // driving: the bar moves every 200 ms; kind 1: only six moves, not surely waiting
        const int moves = kind == 1 ? 5 : 20;
        for (int i = 0; i < moves; ++i) idle(a, t, t + 200, 1000 + i * 60, up(), &out);
        if (kind == 2) idle(a, t, t + 19500, 1000 + (moves - 1) * 60, up(), &out);   // then steady until its wait is over
        if (kind == 3) a.take(foreign(0x21D, 0x04), t);                              // somebody drew just now
        const size_t bars = out.count(hud::kTerminal, 0x227), before = out.v.size();
        const long long began = t;
        idle(a, t, began + 2900, 1000 + (moves - 1) * 60, nav, &out);
        CHECK(log.has("HUD: Route start") == (kind == 0));
        if (kind) { CHECK(out.v.size() == before); continue; }
        CHECK(out.v.size() == before + 5 && out.count(hud::kTerminal, 0x227) == bars);   // once, and no bar
        CHECK(out.v[before].data.size() == 3 + 22 + 2 && out.v[before].data[1] == hud::kF15.street &&
              out.v[before].data[4] == 'R' && out.v[before].data[24] == 't');
        CHECK(out.latin1(hud::kF15.dist) == "" && out.latin1(hud::kF15.unit) == "");
        idle(a, t, began + 3200, 1000, nav, &out);    // hidden, and the text emptied for whoever shows the line next
        const int street = out.last(0x210, hud::kF15.street);
        CHECK(log.has("HUD fields hidden") && street > int(before) && out.v[street].data.size() == 5);
        idle(a, t, t + 6000, 1000, up(), &out);       // the route over: the rpm as before
        CHECK(a.state() == hud::App::kDrawing && out.latin1(hud::kF15.dist) == "1000" && out.latin1(hud::kF15.unit) == "rpm");
    }
}

// the bar without confirmation (a Start), and the checkbox in HUD settings > Config that brings the confirmation back
void barForms() {
    Lines log; Sent out;
    hud::App a(drawing(), out, log);
    long long t = 0;
    idle(a, t, 1000, 812, up(), &out);
    int b = out.last(0x227, hud::kF15.bar);
    const std::vector<uint8_t> bytes = out.v[b].data;
    CHECK(out.v[b].op == hud::kOpStart && a.code() == hud::kCodeDrawing);   // the texts still show that it answers
    // the cluster refuses that form: said once, the number goes on
    for (int i = 0; i < 20; ++i) {
        idle(a, t, t + 200, 1000 + i * 60, up(), &out);
        b = out.last(0x227, hud::kF15.bar);
        a.take(answer(out.v[b], hud::kOpErrorAck), t);
    }
    size_t said = 0;
    for (size_t i = 0; i < log.v.size(); ++i) if (log.v[i].find("cluster error 9 for our 227") != std::string::npos) ++said;
    CHECK(said == 1 && a.state() == hud::App::kDrawing && !log.has("refused our"));
    // ticked: the same bytes as a StartResultAck, sent at once although the value stands
    idle(a, t, t + 1000, 812, up(), &out);
    const size_t bars = out.count(hud::kTerminal, 0x227);
    a.setBarAck(true);
    idle(a, t, t + 400, 812, up(), &out);
    b = out.last(0x227, hud::kF15.bar);
    CHECK(out.count(hud::kTerminal, 0x227) == bars + 1 && out.v[b].op == hud::kOpStartResultAck && out.v[b].data == bytes);
    CHECK(a.confirm() == hud::kConfirmChosen && a.status(t).find(" confirm=1 ") != std::string::npos);
    a.setBarAck(false);
    idle(a, t, t + 400, 812, up(), &out);
    CHECK(out.v[out.last(0x227, hud::kF15.bar)].op == hud::kOpStart && a.confirm() == hud::kConfirmOff);
    // a cluster that confirms it although not asked is not somebody else drawing
    for (int i = 0; i < 20; ++i) {
        idle(a, t, t + 200, 1000 + i * 60, up(), &out);
        a.take(answer(out.v[out.last(0x227, hud::kF15.bar)]), t);
    }
    CHECK(log.has("confirms the bar although not asked") && a.terminal().foreign() == 0 && a.state() == hud::App::kDrawing);
}

bool barShown(const Sent& out) { const int i = out.last(0x204, hud::kF15.bar); return i >= 0 && out.v[i].data[2] == 1; }

// a gear drawn large: the colour, the shapes, the swap, per area; ends in 05 with 04 emptied, and never a confirmation
void checkDrawnGear(const Sent& out, size_t from, uint8_t op, size_t shapes) {
    size_t polygons = 0, swaps = 0;
    for (size_t i = from; i < out.v.size(); ++i) {
        const hud::Out& m = out.v[i];
        if (m.fkt == 0x21D) {
            ++polygons;
            CHECK(m.op == op && m.data[4] == 3 && m.data[5] >= 3 && m.data.size() == 6u + 4u * m.data[5]);
            for (size_t p = 6; p + 3 < m.data.size(); p += 4)      // inside this car's drawing area
                CHECK(((m.data[p] << 8) | m.data[p + 1]) < 207 && ((m.data[p + 2] << 8) | m.data[p + 3]) < 152);
        }
        if (m.fkt == 0x20E) { ++swaps; CHECK(m.op == op && m.data[1] == (swaps == 1 ? 5 : 4) && m.data[3] == (swaps == 1 ? 4 : 5)); }
    }
    CHECK(polygons == 2 * shapes && swaps == 2);
    CHECK(out.last(0x220, 0x04) > out.last(0x21D, 0x04) && out.last(0x220, 0x05) < out.last(0x21D, 0x05));
}

void gears() {
    CHECK(hud::gearLetter(0) == 0 && hud::gearLetter(4) == 0 && hud::gearLetter(13) == 0 && hud::gearLetter(15) == 0);
    CHECK(hud::gearLetter(1) == 'N' && hud::gearLetter(2) == 'R' && hud::gearLetter(3) == 'P');
    CHECK(hud::gearLetter(5) == '1' && hud::gearLetter(9) == '5' && hud::gearLetter(12) == '8');
    const char* const all = "PRN12345678";
    for (const char* c = all; *c; ++c) CHECK(!hud::gearShapes(*c).empty());
    CHECK(hud::gearShapes(0).empty() && hud::gearShapes('9').empty());
    hud::World w = up(); w.gear = 8;                                   // the 4th
    {   // none chosen: heard and logged, the HUD as before
        Lines log; Sent out; hud::App a(drawing(), out, log); long long t = 0;
        idle(a, t, 1000, 812, w, &out);
        CHECK(log.has("gear 4 (driving.gear 8)") && out.latin1(hud::kF15.dist) == "810" && out.latin1(hud::kF15.unit) == "rpm");
        CHECK(out.count(hud::kTerminal, 0x21D) == 0);
    }
    {   // A: the gear on the line above, the rpm as without it, also with four digits; not known, or off again: no gear
        Lines log; Sent out; hud::App a(drawing(), out, log); long long t = 0;
        a.setGear('A');
        idle(a, t, 1000, 1480, w, &out);
        CHECK(out.street() == "D4" && out.latin1(hud::kF15.dist) == "1480" && out.latin1(hud::kF15.unit) == "rpm");
        CHECK(out.count(hud::kTerminal, 0x21D) == 0);
        const int once = out.last(0x210, hud::kF15.street);
        idle(a, t, t + 7000, 1480, w, &out);                           // not written again, only kept visible
        CHECK(out.last(0x210, hud::kF15.street) == once && out.last(0x204, hud::kF15.street) > once);
        w.gear = 2; idle(a, t, t + 600, 812, w, &out);
        CHECK(out.street() == "R");
        w.gear = 0; idle(a, t, t + 600, 812, w, &out);
        CHECK(out.street() == "");
        w.gear = 8; idle(a, t, t + 600, 812, w, &out);
        a.setGear(0); idle(a, t, t + 600, 812, w, &out);
        CHECK(out.street() == "" && out.latin1(hud::kF15.dist) == "810" && out.latin1(hud::kF15.unit) == "rpm");
        a.setGear('A'); idle(a, t, t + 600, 812, w, &out);
        a.take(foreign(0x21D, 0x04), t);                               // somebody may have written a street: not over it
        w.gear = 9; idle(a, t, t + 900, 812, w, &out);
        CHECK(out.street() == "D4");
        idle(a, t, t + 400, 812, w, &out);
        CHECK(out.street() == "D5");
        a.setDraw(false); idle(a, t, t + 600, 812, w, &out);           // hidden: nothing of it stays on the line
        CHECK(out.street() == "" && log.has("HUD fields hidden"));
    }
    for (int i = 0; i < 5; ++i) {   // the driving mode on the top line in A, B and C; Sport draws its own, and no layout shows none
        const char design = "\0ABCD"[i];
        Lines log; Sent out; hud::Options o = drawing(); o.gear = design;
        hud::App a(o, out, log); long long t = 0;
        hud::World m = up(); m.gear = 8;
        const bool line = i >= 1 && i <= 3; const std::string gear = design == 'A' ? "D4" : "", with = design == 'A' ? "D4 " : "";
        idle(a, t, 3000, 1480, m, &out);
        CHECK(out.street() == gear);                                    // not known yet
        m.driveMode = 3; idle(a, t, t + 1000, 1480, m, &out);
        CHECK(out.street() == (line ? with + "COMFORT" : std::string()));
        m.driveMode = 9; idle(a, t, t + 1000, 1480, m, &out);
        CHECK(out.street() == (line ? with + "COMFORT+" : std::string()));
        const int once = out.last(0x210, hud::kF15.street);
        idle(a, t, t + 7000, 1480, m, &out);                            // not written again, only kept visible
        CHECK(out.last(0x210, hud::kF15.street) == once);
        if (line) CHECK(out.last(0x204, hud::kF15.street) > once && out.latin1(hud::kF15.dist) == "1480");
        m.gear = 0; idle(a, t, t + 1500, 1480, m, &out);
        CHECK(out.street() == (line ? "COMFORT+" : ""));
        a.take(foreign(0x21D, 0x04), t);                                // somebody may have written a street: not over it
        m.driveMode = 4; idle(a, t, t + 900, 1480, m, &out);
        CHECK(out.street() == (line ? "COMFORT+" : ""));
        idle(a, t, t + 600, 1480, m, &out);
        CHECK(out.street() == (line ? "SPORT" : ""));
        if (line) { a.setGear('D'); idle(a, t, t + 1500, 1480, m, &out); CHECK(out.street() == "" && a.sportDrawn()); a.setGear(design); idle(a, t, t + 1500, 1480, m, &out); CHECK(out.street() == "SPORT"); }
        m.driveMode = 0; idle(a, t, t + 600, 1480, m, &out);            // not said any more
        CHECK(out.street() == "");
        m.driveMode = 7; idle(a, t, t + 600, 1480, m, &out);
        a.setDraw(false); idle(a, t, t + 600, 1480, m, &out);           // hidden: nothing of it stays on the line
        CHECK(out.street() == "" && log.has("HUD fields hidden"));
    }
    for (int i = 0; i < 6; ++i) {   // a phone's route: nobody draws: the mode is taken off the line. Its arrows come: the line is left to them
        Lines log; Sent out; hud::Options o = drawing(); o.gear = "ABC"[i / 2];
        hud::App a(o, out, log); long long t = 0;
        hud::World m = up(); m.gear = 8; m.driveMode = 3;
        idle(a, t, 3000, 1480, m, &out);
        const int once = out.last(0x210, hud::kF15.street);
        CHECK(out.street() == (i / 2 ? "COMFORT" : "D4 COMFORT") && out.last(0x204, hud::kF15.street) > once);
        m.navActive = true;
        idle(a, t, t + 300, 1480, m, &out);
        if (i % 2) for (int n = 0; n < 6; ++n) a.take(foreign(0x21D, 0x04), t);
        m.driveMode = 4; idle(a, t, t + 5000, 1480, m, &out);
        if (i % 2) CHECK(out.last(0x210, hud::kF15.street) == once && log.has("left to who draws now"));
        else CHECK(out.street() == "" && log.has("HUD fields hidden"));
    }
    for (int design = 0; design < 3; ++design) {   // the F15 of 2026-12-28: error 04 to every bar and shape sent as a Start
        Lines log; Sent out; hud::Options o = drawing(); o.gear = design == 0 ? 0 : design == 1 ? 'B' : 'C';
        hud::App a(o, out, log); long long t = 0; size_t seen = 0, refused = 0;
        for (; t < 6000; t += 20) {
            if (t % 100 == 0) a.take(rpm(1480), t);
            a.step(w, t);
            for (; seen < out.v.size(); ++seen) {
                hud::In m = answer(out.v[seen]);
                if (out.v[seen].op == hud::kOpStart) {
                    ++refused; m.op = hud::kOpError; m.data.assign(4, 0); m.data[0] = 4;
                }
                a.take(m, t + 5);
            }
        }
        CHECK(a.confirm() == hud::kConfirmNeeded && a.status(t).find(" confirm=2 ") != std::string::npos);
        CHECK(refused == 1 && log.has("with confirmation from now on") && a.state() == hud::App::kDrawing);
        CHECK(a.terminal().foreign() == 0 && out.v[out.last(0x227, hud::kF15.bar)].op == hud::kOpStartResultAck);
        CHECK(design == 0 ? barShown(out) : design == 1 ? a.gearDrawn() : a.dialDrawn() && !barShown(out));
        if (design) checkDrawnGear(out, 0, hud::kOpStartResultAck, design == 1 ? 1 : 3);
    }
    {   // the confirmation ticked while the gear stands: drawn again at once, not at the next gear change
        Lines log; Sent out; hud::Options o = drawing(); o.gear = 'B';
        hud::App a(o, out, log); long long t = 0;
        idle(a, t, 5000, 812, w, &out);
        const size_t from = out.v.size();
        a.setBarAck(true); idle(a, t, t + 600, 812, w, &out);
        checkDrawnGear(out, from, hud::kOpStartResultAck, 1);
        CHECK(a.gearDrawn());
    }
    {   // the first drawing is made visible with it, not by the refresh up to 3 s later
        Lines log; Sent out; hud::Options o = drawing(); o.gear = 'B';
        hud::App a(o, out, log); long long t = 0;
        idle(a, t, 1500, 812, w, &out);
        CHECK(a.gearDrawn() && out.last(0x204, 0x05) > out.last(0x20E, 0x04) && out.v[out.last(0x204, 0x05)].data[2] == 1);
    }
    for (int ack = 0; ack < 2; ++ack) {   // B: drawn once per gear, the rpm as before
        Lines log; Sent out; hud::Options o = drawing(); o.barAck = ack; o.gear = 'B';
        hud::App a(o, out, log); long long t = 0;
        const uint8_t op = ack ? hud::kOpStartResultAck : hud::kOpStart;
        w.gear = 8; idle(a, t, 5000, 812, w, &out);
        CHECK(out.latin1(hud::kF15.dist) == "810" && out.latin1(hud::kF15.unit) == "rpm");
        checkDrawnGear(out, 0, op, 1);
        const size_t before = out.v.size();
        w.gear = 10; idle(a, t, t + 1000, 812, w, &out);               // the 6th, two shapes
        checkDrawnGear(out, before, op, 2);
        CHECK(a.state() == hud::App::kDrawing && a.terminal().foreign() == 0);
        // a route: nothing is sent into the arrow's areas once somebody drew there
        hud::World nav = w; nav.navActive = true;
        const size_t route = out.v.size();
        a.take(foreign(0x21D, 0x04), t); a.take(foreign(0x20E, 0x05), t + 10);
        idle(a, t, t + 8000, 812, nav, &out);
        CHECK(out.v.size() == route && log.has("left to who draws now"));
        idle(a, t, t + 8000, 812, w, &out);                            // over: drawn again
        CHECK(out.count(hud::kTerminal, 0x20E) == 6 && a.state() == hud::App::kDrawing);
        a.setGear(0); idle(a, t, t + 600, 812, w, &out);               // unticked: both areas emptied
        CHECK(out.last(0x220, 0x05) > out.last(0x21D, 0x05) && out.last(0x220, 0x04) > out.last(0x21D, 0x04));
    }
    {   // not in one burst with the fields; not when somebody just drew; kept visible by the refresh
        Lines log; Sent out; hud::Options o = drawing(); o.gear = 'B';
        hud::App a(o, out, log); long long t = 0;
        w.gear = 8; idle(a, t, 900, 812, w, &out);
        CHECK(out.count(hud::kTerminal, 0x227) > 0 && out.count(hud::kTerminal, 0x21D) == 0 && !a.gearDrawn());
        idle(a, t, 1500, 812, w, &out);
        CHECK(out.count(hud::kTerminal, 0x21D) == 2 && a.gearDrawn());
        a.take(foreign(0x21D, 0x04), t);
        w.gear = 9; idle(a, t, t + 900, 812, w, &out);
        CHECK(out.count(hud::kTerminal, 0x21D) == 2);
        idle(a, t, t + 400, 812, w, &out);
        CHECK(out.count(hud::kTerminal, 0x21D) == 4);
        idle(a, t, t + 3200, 812, w, &out);
        CHECK(out.last(0x204, 0x05) > out.last(0x20E, 0x04) && out.v[out.last(0x204, 0x05)].data[2] == 1);
    }
    {   // a cluster that answers Starts all the same, the gear's answers late from the queue: still ours
        Lines log; Sent out; hud::Options o = drawing(); o.gear = 'B';
        hud::App a(o, out, log); long long t = 0;
        std::vector<std::pair<long long, hud::In> > due;
        size_t seen = 0;
        for (; t < 20000; t += 20) {
            if (t % 100 == 0) a.take(rpm(1000 + int(t / 10)), t);
            w.gear = 5 + int(t / 2500);
            a.step(w, t);
            for (; seen < out.v.size(); ++seen) if (out.v[seen].fblock == hud::kTerminal)
                due.push_back(std::make_pair(t + (out.v[seen].fkt == 0x21D || out.v[seen].fkt == 0x20E ? 900 : 200), answer(out.v[seen])));
            for (size_t i = 0; i < due.size(); ++i) if (due[i].first == t) a.take(due[i].second, t);
        }
        CHECK(out.count(hud::kTerminal, 0x20E) >= 14 && a.terminal().foreign() == 0 && a.state() == hud::App::kDrawing);
    }
    {   // a full bar at 4000 rpm
        Lines log; Sent out; hud::App a(drawing(), out, log); long long t = 0;
        a.setMaxRpm(4000); idle(a, t, 1000, 2000, up(), &out);
        CHECK(out.barValue() == 127 && log.has("full bar at 4000 rpm"));
        a.setMaxRpm(8000); idle(a, t, 2000, 2000, up(), &out);   // changed while drawing: the bar follows
        CHECK(out.barValue() == 63 && log.has("full bar at 8000 rpm"));
    }
    // the choice's file (bar_rpm.hpp): only what the page offers (not an older version's 4000 or 5000); else the options file
    CHECK(hud::barRpm("6000\n", 1) == 6000 && hud::barRpm("7000", 1) == 7000 && hud::barRpm("8000", 1) == 8000 && hud::barRpmAt(hud::kBarRpmCount - 1) == 8000);
    static const char* const others[] = {"", "0", "4000", "5000", "6500", "9000", "6000x"};
    for (size_t i = 0; i < sizeof others / sizeof others[0]; ++i) CHECK(hud::barRpm(others[i], 4500) == 4500);
}

// ---- the rpm dial (design C) ---------------------------------------------------------------------------------------

long long side(const hud::Point& a, const hud::Point& b, const hud::Point& c) {
    return (long long)(b.x - a.x) * (c.y - a.y) - (long long)(b.y - a.y) * (c.x - a.x);
}
// no two edges that are not neighbours cross: a fill of such a shape leaves no hole
bool simple(const hud::Shape& s) {
    for (size_t i = 0; i < s.size(); ++i)
        for (size_t j = i + 2; j < s.size(); ++j) {
            if (i == 0 && j + 1 == s.size()) continue;
            const hud::Point &a = s[i], &b = s[i + 1], &c = s[j], &d = s[(j + 1) % s.size()];
            const long long p = side(a, b, c), q = side(a, b, d), r = side(c, d, a), u = side(c, d, b);
            if (((p < 0 && q > 0) || (p > 0 && q < 0)) && ((r < 0 && u > 0) || (r > 0 && u < 0))) return false;
        }
    return true;
}
double areaOf(const hud::Shape& s) {
    double sum = 0;
    for (size_t i = 0; i < s.size(); ++i) { const hud::Point &a = s[i], &b = s[(i + 1) % s.size()]; sum += double(a.x) * b.y - double(b.x) * a.y; }
    return sum < 0 ? -sum / 2 : sum / 2;
}

// as main.cpp's sender: a command goes out every so many ms
struct SlowSent : Sent {
    unsigned queued, most;
    SlowSent() : queued(0), most(0) {}
    void send(const hud::Out& m) { Sent::send(m); if (++queued > most) most = queued; }
    unsigned waiting() { return queued; }
    unsigned drop() { const unsigned n = queued; queued = 0; return n; }
};

// the same with the queue itself: what is given up never goes out
struct CutSent : Sent {
    std::vector<size_t> queue; size_t next;
    CutSent() : next(0) {}
    void send(const hud::Out& m) { queue.push_back(v.size()); Sent::send(m); }
    unsigned waiting() { return unsigned(queue.size() - next); }
    unsigned drop() { const unsigned n = waiting(); next = queue.size(); return n; }
};
// the arrow's areas 04 and 05 in the cluster: what each holds and which is seen
struct ArrowPair {
    int ours[2]; bool arrow[2], seen[2], exchange;
    explicit ArrowPair(bool e) : exchange(e) { ours[0] = ours[1] = 0; arrow[0] = arrow[1] = false; seen[0] = false; seen[1] = true; }
    static int at(const hud::Out& c, size_t i) {
        if (c.data.size() <= i + 1 || c.data[i]) return -1;
        return c.data[i + 1] == 0x04 ? 0 : c.data[i + 1] == 0x05 ? 1 : -1;
    }
    void swap(int from, int to) {
        const bool was = seen[to];
        seen[to] = exchange ? seen[from] : true; seen[from] = exchange && was;
    }
    void take(const hud::Out& c) {
        const int i = at(c, 0);
        if (c.fblock != hud::kTerminal || i < 0) return;
        if (c.fkt == 0x220) { ours[i] = 0; arrow[i] = false; }
        if (c.fkt == 0x21D) ++ours[i];
        if (c.fkt == 0x204) seen[i] = c.data[2] != 0;
        if (c.fkt == 0x20E && at(c, 2) >= 0) swap(i, at(c, 2));
    }
    void arrowDrawn() { arrow[0] = true; swap(1, 0); ours[1] = 0; arrow[1] = false; }   // as nbt_cluster: 05 emptied last
    bool arrowAlone() const {
        for (int i = 0; i < 2; ++i) if (seen[i] && ours[i]) return false;
        return (seen[0] && arrow[0]) || (seen[1] && arrow[1]);
    }
};

void dial() {
    // the segments: nearest, none at rest, all at the full rpm, and steady at a change
    CHECK(hud::dialLit(0, 6000, -1) == 0 && hud::dialLit(690, 6000, -1) == 1 && hud::dialLit(2480, 6000, -1) == 5);
    CHECK(hud::dialLit(6000, 6000, -1) == 12 && hud::dialLit(9000, 6000, -1) == 12 && hud::dialLit(-5, 6000, -1) == 0);
    CHECK(hud::dialLit(4000, 8000, -1) == 6 && hud::dialLit(3500, 7000, -1) == 6);
    CHECK(hud::dialLit(760, 6000, 1) == 1 && hud::dialLit(805, 6000, 1) == 2 && hud::dialLit(740, 6000, 2) == 2 && hud::dialLit(695, 6000, 2) == 1);
    CHECK(hud::dialLit(5000, 6000, 1) == 10 && hud::dialLit(6000, 6000, 11) == 12 && hud::dialLit(0, 6000, 1) == 0);
    // the shapes: right of BMW's bar and of a rpm of four digits, inside the drawing area, whole, within one command, and more filled with each segment
    const char* const all = "PRN12345678";
    double before = 0;
    for (int lit = 0; lit <= hud::kDialSegments; ++lit) {
        double filled = 0;
        for (int half = 0; half < 2; ++half) {
            const hud::Shape s = hud::dialHalf(half, lit);
            CHECK(s.size() >= 3 && s.size() <= size_t(hud::kShapePoints) && simple(s));
            for (size_t i = 0; i < s.size(); ++i) CHECK(s[i].x >= 48 && s[i].x < 207 && s[i].y >= 0 && s[i].y < 152);
            filled += areaOf(s);
        }
        CHECK(filled > before + (lit ? 80 : 0));
        before = filled;
    }
    for (const char* c = all; *c; ++c) {                               // the gear clear of the teeth
        const std::vector<hud::Shape> s = hud::dialShapes(12, *c);
        CHECK(s.size() == 2 + hud::gearShapes(*c).size());
        for (size_t i = 2; i < s.size(); ++i) for (size_t k = 0; k < s[i].size(); ++k) {
            const int x = s[i][k].x - hud::kDialX, y = s[i][k].y - hud::kDialY, r = hud::kDialR - hud::kDialTooth - 5;
            CHECK(x * x + y * y < r * r);
        }
    }
    CHECK(hud::dialShapes(3, 0).size() == 2);
    hud::World w = up(); w.gear = 8;
    for (int ack = 0; ack < 2; ++ack) {   // drawn in the bar's place, once while nothing changes; the bar back when unticked
        Lines log; Sent out; hud::Options o = drawing(); o.barAck = ack; o.gear = 'C';
        hud::App a(o, out, log); long long t = 0;
        const uint8_t op = ack ? hud::kOpStartResultAck : hud::kOpStart;
        idle(a, t, 900, 812, w, &out);
        CHECK(!a.dialDrawn() && barShown(out) && out.barValue() > 0);  // the bar until the dial stands
        idle(a, t, 9000, 812, w, &out);
        CHECK(a.dialDrawn() && !a.gearDrawn() && !barShown(out) && out.latin1(hud::kF15.dist) == "810");
        checkDrawnGear(out, 0, op, 3);
        CHECK(out.last(0x204, hud::kF15.bar) > out.last(0x20E, 0x04) && out.v[out.last(0x204, 0x05)].data[2] == 1);
        const size_t bars = out.count(hud::kTerminal, 0x227), styles = out.count(hud::kTerminal, 0x21B);
        size_t from = out.v.size();
        idle(a, t, t + 1000, 3000, w, &out);                           // more rpm: drawn again, the bar is not
        checkDrawnGear(out, from, op, 3);
        CHECK(out.count(hud::kTerminal, 0x227) == bars && out.count(hud::kTerminal, 0x21B) == styles);
        from = out.v.size();
        w.gear = 9; idle(a, t, t + 1000, 3000, w, &out);               // another gear at the same rpm
        checkDrawnGear(out, from, op, 3);
        w.gear = 0; idle(a, t, t + 1000, 3000, w, &out);               // not known: the ring stays, empty
        CHECK(a.dialDrawn());
        CHECK(a.state() == hud::App::kDrawing && a.terminal().foreign() == 0);
        a.setGear(0); idle(a, t, t + 1000, 3000, w, &out);
        CHECK(!a.dialDrawn() && barShown(out) && out.barValue() == 127);
        CHECK(out.last(0x220, 0x05) > out.last(0x21D, 0x05) && out.last(0x220, 0x04) > out.last(0x21D, 0x04));
        a.setGear('C'); w.gear = 8; idle(a, t, t + 1000, 3000, w, &out);
        a.setGear('B'); idle(a, t, t + 1000, 3000, w, &out);           // C to B: the bar beside the number again
        CHECK(a.gearDrawn() && !a.dialDrawn() && barShown(out) && out.barValue() == 127);
        // a route: the arrows come, nothing more is drawn; the bar is given back
        a.setGear('C'); idle(a, t, t + 1000, 3000, w, &out);
        hud::World nav = w; nav.navActive = true;
        const size_t drawn = out.count(hud::kTerminal, 0x21D);
        a.step(nav, t);
        a.take(foreign(0x21D, 0x04), t + 600); a.take(foreign(0x20E, 0x05), t + 610);
        t += 620; idle(a, t, t + 6000, 1500, nav, &out);
        CHECK(out.count(hud::kTerminal, 0x21D) == drawn && !a.dialDrawn());
        if (!ack) CHECK(log.has("left to who draws now") && barShown(out));
        idle(a, t, t + 8000, 1500, w, &out);
        CHECK(a.dialDrawn() && !barShown(out));
    }
    for (int ms = 15; ms <= 240; ms *= 2) {   // revving on a slow bus, without the dial and with it
        unsigned most[2]; double perSecond = 0;
        for (int with = 0; with < 2; ++with) {
            Lines log; SlowSent out; hud::Options o = drawing(); o.gear = with ? 'C' : 0;
            hud::App a(o, out, log); long long t = 0;
            w.gear = 12; size_t swaps = 0;
            for (; t < 60000; t += 5) {
                if (t % ms == 0 && out.queued) --out.queued;
                if (t % 100 == 0) { const int up = int(t % 6000); a.take(rpm(700 + (up < 3000 ? up : 6000 - up) * 5 / 3), t); }
                if (t % 20 == 0) a.step(w, t);
                if (t == 30000) swaps = out.count(hud::kTerminal, 0x20E);
            }
            most[with] = out.most;
            perSecond = double(out.count(hud::kTerminal, 0x20E) - swaps) / 2 / 30;
        }
        printf("%d ms a command: at most %u waiting without the dial, %u with it, %.1f drawings a second\n", ms, most[0], most[1], perSecond);
        CHECK(most[0] < 40 && most[1] < 40 && (ms > 15 || perSecond >= 2.0));   // the queue holds 128
    }
    {   // a cluster that refuses the shapes: the bar comes back and stays, the rpm goes on
        for (int ack = 0; ack < 2; ++ack) {
            Lines log; Sent out; hud::Options o = drawing(); o.barAck = ack; o.gear = 'C'; w.gear = 8;
            hud::App a(o, out, log); long long t = 0; size_t seen = 0;
            for (; t < 15000; t += 20) {
                if (t % 100 == 0) a.take(rpm(1000 + int(t / 10)), t);
                a.step(w, t);
                for (; seen < out.v.size(); ++seen) {
                    const hud::Out& m = out.v[seen];
                    if (m.fkt == 0x21D) a.take(answer(m, hud::kOpErrorAck), t + 5);
                    else if (m.op != hud::kOpStart) a.take(answer(m), t + 5);
                }
            }
            CHECK(log.has("refuses the dial's shapes") && !a.dialDrawn() && barShown(out) && a.state() == hud::App::kDrawing);
            CHECK(out.count(hud::kTerminal, 0x20E) == 2);
        }
    }
    {   // iDrive's navigation while the dial is drawn all the time: noticed, although our own shapes go into the same areas
        Lines log; Sent out; hud::Options o = drawing(); o.gear = 'C'; w.gear = 8;
        hud::App a(o, out, log); long long t = 0; size_t seen = 0;
        for (; t < 12000; t += 20) {
            if (t % 100 == 0) a.take(rpm(800 + int(t % 3000)), t);
            a.step(w, t);
            for (; seen < out.v.size(); ++seen) if (out.v[seen].op != hud::kOpStart) a.take(answer(out.v[seen]), t + 5);
            if (t >= 10000 && t < 10100) a.take(foreign(t == 10040 ? 0x20E : 0x21D, 0x04), t + 7);
        }
        CHECK(log.has("someone else draws in the HUD") && a.state() == hud::App::kAside && barShown(out));
    }
}

// Sport HUD layout (design D): M-style rev band, scale digits, large gear, divider and SPORT label; hides bar and texts
void sport() {
    // fill steps and hysteresis across 6000, 7000, 8000 rpm
    for (int maxRpm = 6000; maxRpm <= 8000; maxRpm += 1000) {
        CHECK(hud::sportLit(-50, maxRpm, -1) == 0 && hud::sportLit(0, maxRpm, -1) == 0);
        CHECK(hud::sportLit(maxRpm, maxRpm, -1) == hud::kSportSteps && hud::sportLit(maxRpm + 900, maxRpm, -1) == hud::kSportSteps);
        const int mid = maxRpm / 2;
        CHECK(hud::sportLit(mid, maxRpm, -1) == hud::kSportSteps / 2);
        const int step = maxRpm / hud::kSportSteps;
        const int at5 = 5 * step;
        CHECK(hud::sportLit(at5 + step / 2, maxRpm, 5) == 5);                  // inside hysteresis band
        CHECK(hud::sportLit(at5 + step * 7 / 10, maxRpm, 5) == 6);             // crosses up
        CHECK(hud::sportLit(at5 - step / 2, maxRpm, 5) == 5);                  // inside hysteresis band going down
        CHECK(hud::sportLit(at5 - step * 7 / 10, maxRpm, 5) == 4);             // crosses down
    }
    // driving mode labels: known BMW CDS values and unknown -> 0 (no static text)
    CHECK(!hud::driveModeLabel(-1) && !hud::driveModeLabel(0) && !hud::driveModeLabel(1) && !hud::driveModeLabel(10));
    CHECK(std::string(hud::driveModeLabel(2)) == "COMFORT" && std::string(hud::driveModeLabel(3)) == "COMFORT" && std::string(hud::driveModeLabel(4)) == "SPORT");
    CHECK(std::string(hud::driveModeLabel(5)) == "SPORT+" && std::string(hud::driveModeLabel(7)) == "ECO PRO");
    CHECK(std::string(hud::driveModeLabel(8)) == "ECO PRO+" && std::string(hud::driveModeLabel(9)) == "COMFORT+");
    // every combination of lit, maxRpm, gear and driving mode produces valid bounded polygons with allowed 6WA-full colours
    static const char gears[] = {0, 'P', 'R', 'N', '1', '2', '3', '4', '5', '6', '7', '8'};
    static const int modes[] = {0, 2, 3, 4, 5, 6, 7, 8, 9};
    for (int maxRpm = 6000; maxRpm <= 8000; maxRpm += 1000)
        for (int lit = 0; lit <= hud::kSportSteps; ++lit)
            for (size_t gi = 0; gi < sizeof gears; ++gi)
                for (size_t mi = 0; mi < sizeof modes / sizeof modes[0]; ++mi) {
                    const std::vector<hud::ColouredShape> shapes = hud::sportShapes(lit, maxRpm, gears[gi], modes[mi]);
                    CHECK(shapes.size() >= (modes[mi] ? 16u : 12u) && shapes.size() <= 34u);
                    bool hasTrack = false, hasFill = false, hasInk = false;
                    for (size_t i = 0; i < shapes.size(); ++i) {
                        const uint8_t c = shapes[i].colour;
                        CHECK(c == hud::kSportTrackColour || c == hud::kSportFillColour || c == hud::kSportInkColour);
                        hasTrack = hasTrack || c == hud::kSportTrackColour;
                        hasFill = hasFill || c == hud::kSportFillColour;
                        hasInk = hasInk || c == hud::kSportInkColour;
                        const hud::Shape& s = shapes[i].shape;
                        CHECK(s.size() >= 3 && s.size() <= size_t(hud::kShapePoints));
                        if (gi == 0 || lit == 0) CHECK(simple(s));
                        for (size_t p = 0; p < s.size(); ++p)          // what a HUD shows of the area
                            CHECK(s[p].x >= 24 && s[p].x <= 144 && s[p].y >= 0 && s[p].y <= 113);
                    }
                    CHECK(hasTrack && hasInk && hasFill == (lit > 0));
                }
    // full App run with design D: draws Sport shapes (no static mode text when mode=0), redraws when driveMode arrives
    hud::World w = up(); w.gear = 8;
    {
        Lines log; Sent out; hud::Options o = drawing(); o.gear = 'D';
        hud::App a(o, out, log); long long t = 0;
        idle(a, t, 5000, 2400, w, &out);
        CHECK(a.state() == hud::App::kDrawing && a.sportDrawn() && !a.dialDrawn() && !barShown(out));
        const size_t shapesBefore = out.count(hud::kTerminal, 0x21D);
        CHECK(shapesBefore >= 10 && out.count(hud::kTerminal, 0x20E) >= 2);
        // always ends in drawB (05) with drawA (04) cleared so a phone route's first arrow into 04 never overlaps Sport
        CHECK(out.last(0x220, hud::kF15.drawA) > out.last(0x20E, hud::kF15.drawA));
        CHECK(out.latin1(hud::kF15.dist).empty() && out.latin1(hud::kF15.unit).empty());
        // live driving.mode arrives: Sport redraws with divider + mode label
        w.driveMode = 5;
        idle(a, t, 6000, 2400, w, &out);
        CHECK(out.count(hud::kTerminal, 0x21D) > shapesBefore && log.has("driving mode SPORT+ (driving.mode 5)"));
        // switching to No gear restores "rpm", dist and the distance bar
        a.setGear(0);
        idle(a, t, 8000, 2400, w, &out);
        CHECK(!a.sportDrawn() && barShown(out));
        CHECK(out.latin1(hud::kF15.dist) == "2400" && out.latin1(hud::kF15.unit) == "rpm");
    }
    {   // a cluster that refuses Sport's shapes: falls back to the bar and restores "rpm"
        Lines log; Sent out; hud::Options o = drawing(); o.gear = 'D';
        hud::App a(o, out, log); long long t = 0; size_t seen = 0;
        for (; t < 15000; t += 20) {
            if (t % 100 == 0) a.take(rpm(1500 + int(t / 10)), t);
            a.step(w, t);
            for (; seen < out.v.size(); ++seen) {
                const hud::Out& m = out.v[seen];
                if (m.fkt == 0x21D) a.take(answer(m, hud::kOpErrorAck), t + 5);
                else if (m.op != hud::kOpStart) a.take(answer(m), t + 5);
            }
        }
        CHECK(log.has("refuses Sport's shapes") && !log.has("the dial's shapes") && !a.sportDrawn() && barShown(out) && a.state() == hud::App::kDrawing);
        CHECK(out.latin1(hud::kF15.unit) == "rpm" && out.street() == "SPORT+");     // the mode as in the other layouts then
        a.setGear('C');                                                // refused for Sport only: the dial is tried
        idle(a, t, 18000, 1500, w, &out);
        CHECK(a.dialDrawn());
        a.setGear('D');
        idle(a, t, 21000, 1500, w, &out);
        CHECK(!a.sportDrawn());
        a.setDraw(false); idle(a, t, 22000, 1500, w, &out);            // off and on again is one more try
        a.setDraw(true); idle(a, t, 26000, 1500, w, &out);
        CHECK(a.sportDrawn());
    }
    {   // slow-bus queue & redraw-rate check in worst-case Sport (8000 rpm, COMFORT+, revving + switching to Large)
        Lines log; SlowSent out; hud::Options o = drawing(); o.gear = 'D'; o.maxRpm = 8000;
        hud::App a(o, out, log); long long t = 0;
        hud::World sw = up(); sw.gear = 8; sw.driveMode = 9;   // COMFORT+
        size_t swaps = 0;
        for (; t < 60000; t += 5) {
            if (t % 15 == 0 && out.queued) --out.queued;
            if (t % 100 == 0) { const int upR = int(t % 6000); a.take(rpm(700 + (upR < 3000 ? upR : 6000 - upR) * 2), t); }
            if (t == 45000) a.setGear('B');
            if (t == 47000) a.setGear('D');
            if (t % 20 == 0) a.step(sw, t);
            if (t == 10000) swaps = out.count(hud::kTerminal, 0x20E);
        }
        const double perSecond = double(out.count(hud::kTerminal, 0x20E) - swaps) / 2.0 / 50.0;
        printf("Sport 8000 rpm COMFORT+ (15 ms/cmd): at most %u waiting, %.2f redraws/s\n", out.most, perSecond);
        CHECK(out.most < 95 && perSecond >= 0.8);
    }
    // a phone's route starts at any point of a redraw: its first arrow, drawn into 04 without emptying it, is seen and stands
    // alone. Whether 20E exchanges what the two areas show or shows the second one is not known: both. With confirmed shapes
    // (as the F15) and without; the arrow's answers are not taken for ours, so the HUD is not hidden over it later
    for (int kind = 0; kind < 8; ++kind) for (long long start = 10000; start < 12000; start += 40) {
        Lines log; CutSent out; hud::Options o = drawing(); o.gear = kind & 2 ? 'C' : 'D'; o.barAck = (kind & 4) != 0;
        hud::App a(o, out, log); hud::World sw = up(); sw.gear = 8; sw.driveMode = 5;
        ArrowPair pair((kind & 1) != 0); size_t cut = 0; bool area = true;
        for (long long t = 0; t < start + 5000; t += 5) {
            if (t % 15 == 0 && out.waiting()) {
                const hud::Out& c = out.v[out.queue[out.next++]];
                pair.take(c);
                if (c.fkt == 0x204 && c.data[1] == hud::kF15.area) area = c.data[2] != 0;
                if (c.fblock == hud::kTerminal && c.op != hud::kOpStart) a.take(answer(c), t);
            }
            if (t % 100 == 0) { const int u = int(t % 6000); a.take(rpm(700 + (u < 3000 ? u : 6000 - u) * 4 / 3), t); }
            if (t == start) { sw.navActive = true; cut = out.waiting(); }
            if (t == start + 200) {
                pair.arrowDrawn();
                for (int n = 0; n < 6; ++n) a.take(foreign(0x21D, 0x04), t);
                a.take(foreign(0x20E, 0x05), t);
            }
            if (t % 20 == 0) a.step(sw, t);
            if (t == start) CHECK(out.waiting() <= (kind & 4 ? 9u : cut ? 4u : 0u));   // confirmed: "Route start" too
        }
        CHECK(pair.arrowAlone() && area);
    }
}

hud::Heard heard(uint8_t block, uint16_t fkt, const char* bytes, size_t n) {
    hud::Heard m;
    memset(&m, 0, sizeof m);
    m.src = 0x3002; m.dst = 0x0101; m.fblock = block; m.fkt = fkt; m.op = hud::kOpStatus; m.len = unsigned(n);
    memcpy(m.data, bytes, n > sizeof m.data ? sizeof m.data : n);
    return m;
}
// HUD settings > Navigation log: a speed limit is found in messages of any form; places and street names stay out
void navLog() {
    Lines log;
    static hud::NavLogOf<Lines> n(log);
    n.take(heard(0x52, 0x100, "\x32", 1), 0);
    CHECK(log.v.empty());                                              // unticked: nothing
    n.set(true, 0);
    const int limits[] = {50, 70, 100, 50};
    for (long long t = 0; t < 40000; t += 100) {
        const int limit = limits[t / 10000];
        const char alone[] = {char(limit)};
        // a position that moves on, a counter, the limit: in one message
        const char mixed[] = {char(0x2A), char(t / 100), char(t / 700), char(limit), char(t / 300)};
        // a position that stands still for 10 s at a time
        const char place[] = {char(0x25), char(0x6B + t / 10000), char(0xB3 + t / 10000), char(0x57), char(0x47), char(0xC1 + t / 10000), char(0x3D), char(0x59)};
        n.take(heard(0x52, 0x101, alone, 1), t);
        n.take(heard(0x52, 0x102, mixed, 5), t);
        n.take(heard(0x52, 0x103, place, 8), t);
        n.take(heard(0x52, 0x104, t < 20000 ? "Hauptstrasse 7 Berlin" : "Ringstrasse 11 Berlin", 21), t);
        n.take(heard(0x52, 0x105, t < 20000 ? "Amselweg" : "Gartenst", 8), t);
        n.take(heard(0x25, 0x106, t < 20000 ? "\x32" : "\x46", 1), t);   // another block: only that it was heard
        n.step(t);
    }
    CHECK(log.has("52/00 101 op C heard: from 3002 to 0101, 1 bytes: 50"));
    CHECK(log.has("52/00 101 op C byte 0: 50 -> 70") && log.has("52/00 101 op C byte 0: 70 -> 100") && log.has("52/00 101 op C byte 0: 100 -> 50"));
    CHECK(log.has("52/00 102 op C byte 3: 50 -> 70") && log.has("52/00 102 op C byte 3: 100 -> 50"));
    CHECK(!log.has("102 op C byte 1") && !log.has("102 op C byte 2") && !log.has("102 op C byte 4"));
    CHECK(log.has("52/00 103 op C heard: from 3002 to 0101, 8 bytes: .. .. .. .. .. .. .. .."));
    size_t place = 0;                                                  // three moves of three bytes: one of them looks like 110
    for (size_t i = 0; i < log.v.size(); ++i) place += log.v[i].find("103 op C byte") != std::string::npos;
    CHECK(place <= 1);
    CHECK(log.has("52/00 104 op C heard: from 3002 to 0101, 21 bytes") && !log.has("21 bytes:") && !log.has("104 op C byte"));
    CHECK(log.has("52/00 105 op C heard: from 3002 to 0101, 8 bytes") && !log.has("8 bytes: 6") && !log.has("105 op C byte"));
    CHECK(log.has("25/00 106 op C heard: from 3002 to 0101, 1 bytes") && !log.has("106 op C byte"));
    n.set(false, 40000);
    const size_t lines = log.v.size();
    CHECK(lines < 25 && log.has("navigation log: unticked"));
    n.take(heard(0x52, 0x107, "\x32", 1), 41000);
    CHECK(log.v.size() == lines);
    // it cannot fill its log: a byte that changes for ever is given up, functions without end are only counted
    n.set(true, 50000);
    const size_t before = log.v.size();
    for (long long t = 50000; t < 550000; t += 2000) {
        const char v[] = {char(t / 2000)};
        n.take(heard(0x05, 0x200, v, 1), t);
        for (int i = 0; i < 4; ++i) n.take(heard(0x52, uint16_t(0x300 + t / 500 + i), v, 1), t);
        n.step(t + 1900);
    }
    CHECK(log.has("changes often: no more of it") && log.has("not kept"));
    CHECK(log.v.size() - before < 320 + 40 + 12);
}

// the longer messages, as 52/00 27B and CD/01 20F: a limit beside a place on the move and a street name is found, the
// name is not shown in any coding, and another length is another form
void navLogLong() {
    Lines log;
    static hud::NavLogOf<Lines> n(log);
    n.set(true, 0);
    static const char* const streets[] = {"Hauptstr", "Gartenst", "Amselweg", "Ringzeil"};
    const int limits[] = {50, 70, 130, 100};
    for (long long t = 0; t < 40000; t += 100) {
        const int at = int(t / 10000);
        char a[49] = {0}, b[45] = {0};
        for (int i = 0; i < 8; ++i) a[i] = char((t / 100 * (37 + 2 * i) + 11 * i + 150) & 0xFF);          // on the move
        a[8] = char(limits[at]);
        for (int i = 9; i < 12; ++i) a[i] = char((t / 100 * (41 + 2 * i)) & 0xFF);
        memcpy(a + 14, streets[at], 8);
        for (int i = 0; i < 8; ++i) b[2 * i] = streets[at][i];                                      // UTF-16
        memcpy(b + 20, at % 2 ? "M\xC3\xBCnd" : "K\xC3\xB6ln", 5);
        memcpy(b + 28, at % 2 ? "D\xFCrn" : "K\xF6ln", 4);                                           // Latin-1
        b[40] = char(limits[at]);
        n.take(heard(0x52, 0x27B, a, 31), t);
        n.take(heard(0xCD, 0x20F, b, sizeof b), t);
        if (t % 1000 == 0) n.take(heard(0xCD, 0x20F, b, 20), t);
        n.take(heard(0x52, 0x243, a, 49), t);                                                       // too long: only heard
        n.step(t);
    }
    CHECK(log.has("52/00 27B op C heard: from 3002 to 0101, 31 bytes") && !log.has("31 bytes:"));
    CHECK(log.has("27B op C byte 8: 50 -> 70") && log.has("27B op C byte 8: 70 -> 130") && log.has("27B op C byte 8: 130 -> 100"));
    CHECK(log.has("CD/00 20F op C byte 40: 50 -> 70") && log.has("CD/00 20F op C byte 40: 130 -> 100"));
    CHECK(log.has("20F op C heard: from 3002 to 0101, 45 bytes") && log.has("20F op C heard: from 3002 to 0101, 20 bytes"));
    CHECK(log.has("243 op C heard") && !log.has("243 op C byte"));
    for (int i = 14; i < 22; ++i) { char part[32]; snprintf(part, sizeof part, "27B op C byte %d:", i); CHECK(!log.has(part)); }
    for (int i = 0; i < 32; ++i) { char part[32]; snprintf(part, sizeof part, "20F op C byte %d:", i); CHECK(!log.has(part)); }
    // a text of ever other lengths: eight are followed, the rest share one line and leave room for the others
    const size_t lines = log.v.size();
    char name[49]; memset(name, 'a', sizeof name);
    for (int round = 0; round < 2; ++round) for (int len = 13; len <= 48; ++len) n.take(heard(0x52, 0x300, name, len), 41000);
    CHECK(log.v.size() == lines + 9 && log.has("21 bytes (many lengths: no more of them)"));
    n.step(61000);
    CHECK(log.has("; clock "));
}

// pictures (picture.hpp): unpacked again they are what was drawn, and the test's fits below the 6 KB
void pictures() {
    hud::Picture noise(37, 11);
    for (size_t i = 0; i < noise.px.size(); ++i) noise.px[i] = i < 150 ? 0xFF000000u + unsigned(i) * 77 : (i / 9 % 3) * 0x01020304u;
    const hud::Picture all[] = {noise, hud::testPicture(286, 150, 1), hud::testPicture(286, 150, 2),
                                hud::testPicture(180, 60, 1), hud::testPicture(16, 16, 2), hud::Picture(127, 2)};
    for (size_t n = 0; n < sizeof all / sizeof all[0]; ++n) {
        const std::vector<uint8_t> d = hud::packPicture(all[n]);
        std::vector<uint32_t> px;
        size_t at = 0;
        CHECK(d.size() % 8 == 0 && d.back() == 0);
        while (at < d.size() && d[at]) {
            const unsigned count = d[at] & 0x7F, runs = d[at] & 0x80;
            ++at;
            for (unsigned k = 0; k < (runs ? 1 : count); ++k, at += 4) {
                CHECK(at + 4 <= d.size());
                if (at + 4 > d.size()) return;
                const uint32_t c = uint32_t(d[at]) << 24 | uint32_t(d[at + 3]) << 16 | uint32_t(d[at + 2]) << 8 | d[at + 1];
                px.insert(px.end(), runs ? count : 1, c);
            }
        }
        CHECK(px == all[n].px && d.size() - at >= 1 && d.size() - at <= 8);
    }
    for (int d = 1; d <= 2; ++d) {
        const size_t bytes = hud::packPicture(hud::testPicture(286, 150, d)).size();
        printf("area test %d's picture: %u bytes\n", d, unsigned(bytes));
        CHECK(bytes <= size_t(hud::kPictureMax));
    }
}

// the frames 01 and 03 and the areas 15 and 16 in the cluster, from what the queue really sent
struct Frames {
    bool on[256], exchange; int swapped;
    explicit Frames(bool e) : exchange(e), swapped(0) { for (int i = 0; i < 256; ++i) on[i] = false; on[1] = true; }
    void take(const hud::Out& c) {
        if (c.fblock != hud::kTerminal || c.data.size() < 3) return;
        const int from = c.data[1];
        if (c.fkt == 0x204) on[from] = c.data[2] != 0;
        if (c.fkt == 0x20E && c.data.size() == 4) {
            const int to = c.data[3]; const bool was = on[to];
            on[to] = exchange ? on[from] : true; on[from] = exchange && was;
            if (from == 1 && to == 3) ++swapped;
            if (from == 3 && to == 1) --swapped;
        }
    }
};
// area test 2 cut off at any moment, also with its commands still in the queue: every swap sent is undone, nothing of it
// stays, and frame 1 is on for whoever draws. The test is unticked 1 s later, so that it does not start again
void cutFrameTest() {
    enum { kRoute, kRouteQuiet, kOthers, kOnce, kLink, kLinkRoute, kLinkOff, kOff, kUntick, kUntickRoute, kEvents };
    for (int kind = 0; kind < 4; ++kind) for (int e = 0; e < kEvents; ++e) {
        unsigned dark = 0, left = 0, wrong = 0, prep = 0, quiet = 0, over = 0, stale = 0, most = 0;
        for (long long at = 2060; at < 6400; at += 60) {
            const long long soon = 20 + at / 60 % 5 * 20;         // the route begins so long after the untick
            size_t then = 0; bool open = false;
            Lines log; CutSent out; hud::Options o = drawing(); o.gear = kind & 2 ? 'D' : 'A';
            hud::App a(o, out, log); hud::World w = up(); w.gear = 8; Frames f((kind & 1) != 0);
            for (long long t = 0; t < at + 6000; t += 5) {
                if (t % 15 == 0 && out.waiting()) {
                    const hud::Out c = out.v[out.queue[out.next++]];
                    f.take(c);
                    if (c.fblock == hud::kTerminal && c.op != hud::kOpStart) {
                        hud::In m = answer(c);
                        if (c.fkt == 0xC04) { hud::put16(m.data, 286); hud::put16(m.data, 150); }
                        a.take(m, t);
                    }
                }
                if (t == 2000) a.setTest(hud::kTestFrame3, true);
                if (t == at) {
                    if (a.framesToRestore() && !a.frameSwapped()) ++prep;
                    then = out.v.size(); open = a.framesToRestore();
                    if (e == kOnce) a.take(foreign(0x21D, 0x04), t);
                    if (e == kRoute || e == kRouteQuiet) w.navActive = true;
                    if (e == kLink || e == kLinkRoute || e == kLinkOff) w.linkUp = false;
                    if (e == kOff || e == kLinkOff) a.setDraw(false);
                    if (e == kUntick || e == kUntickRoute) a.setTest(hud::kTestFrame3, false);
                }
                if (e == kUntickRoute && t == at + soon) w.navActive = true;
                if ((e == kOthers && t == at) || ((e == kRoute || e == kUntickRoute) && t == at + 300))
                    for (int n = 0; n < 6; ++n) a.take(foreign(0x21D, 0x04), t);
                if (e == kRouteQuiet && t == at + 2500 && (!f.on[1] || f.on[3])) ++quiet;    // the last rpm or "Route start" is to be seen
                if (t == at + 1000) { w.linkUp = true; if (e == kLinkRoute) w.navActive = true; a.setTest(hud::kTestFrame3, false); }
                if (t % 100 == 0) a.take(rpm(t % 2000 < 1000 ? 812 : 4000), t);
                if (t % 20 == 0) a.step(w, t);
                if (out.waiting() > most) most = out.waiting();
                if (e == kOnce && t > at && t < at + 1000)
                    for (; then < out.v.size(); ++then) if (out.v[then].fkt == 0x20E && out.v[then].data[1] == 0x01) ++over;
            }
            if (e == kLinkOff && open && f.on[1]) ++stale;
            if (!f.on[1] && e != kLinkOff && e != kOff && e != kRouteQuiet) ++dark;      // those hide our fields, frame 1 with them
            if (f.on[3] || f.on[0x15] || f.on[0x16] || a.framesToRestore()) ++left;
            if (f.swapped) ++wrong;
        }
        if (dark || left || wrong || quiet || over || stale || most >= 120)
            printf("area test 2 cut off, kind %d event %d: %u dark, %u left, %u swapped, %u quiet, %u over, %u stale, %u waiting\n",
                   kind, e, dark, left, wrong, quiet, over, stale, most);
        CHECK(!dark && !left && !wrong && !quiet && !over && !stale && prep > 5 && most < 120);   // the queue has room for 128
    }
}

// HUD settings > Area test:
//   1: wide picture on frame 1 (15, 16) on tx 0
//   2: wide picture on frame 3 (PR 462 sequence: hide 01/02/03/0F/12/14/15/16, C05 on tx 3, 1 s wait, swap 16->15 & 01->03, show 01)
//   3: read-only C04 scan of 01..3F + 82/02
void areaTest() {
    hud::World w = up(); w.gear = 8;
    // test 1 (Frame 1) and test 2 (Frame 3): size known, no size answer, and picture refused
    for (int i = 0; i < 2; ++i) for (int kind = 0; kind < 3; ++kind) {
        Lines log; Sent out; hud::Options o = drawing(); o.barAck = true; o.gear = 'B';
        hud::App a(o, out, log); long long t = 0; size_t seen = 0;
        const int width = kind ? int(hud::kWideW) : 180, height = kind ? int(hud::kWideH) : 60;
        const int digit = i == hud::kTestFrame1 ? 1 : 2;
        size_t pics = 0, swapTo3 = 0, swapTo1 = 0;
        for (; t < 24000; t += 20) {
            if (t == 3000) a.setTest(i, true);
            if (t == 15000) a.setTest(i, false);
            if (t % 100 == 0) a.take(rpm(1000 + int(t / 20)), t);
            a.step(w, t);
            for (; seen < out.v.size(); ++seen) {
                const hud::Out& c = out.v[seen];
                if (c.fkt == 0x20E && c.data.size() == 4 && c.data[1] == 0x01 && c.data[3] == 0x03) ++swapTo3;
                if (c.fkt == 0x20E && c.data.size() == 4 && c.data[1] == 0x03 && c.data[3] == 0x01) ++swapTo1;
                if (c.fkt == 0xC05) {
                    ++pics;
                    CHECK(c.op == hud::kOpStartResultAck && c.tx == (i == hud::kTestFrame3 ? 3u : 0u));
                    static const uint8_t head[] = {0, 0, 0, 0, 1, 1, 1, 1};
                    CHECK(c.data.size() > 10 && !memcmp(&c.data[2], head, sizeof head));
                    CHECK(std::vector<uint8_t>(c.data.begin() + 10, c.data.end()) == hud::packPicture(hud::testPicture(width, height, digit)));
                    hud::In m = answer(c);
                    if (kind == 2) { m.op = hud::kOpErrorAck; m.data.clear(); hud::put16(m.data, 0x0C01); }
                    else { m.data.push_back(c.data[9]); m.data.push_back(1); }
                    a.take(m, t + 5);
                } else if (c.fkt == 0xC04) {
                    if (kind == 1) continue;
                    hud::In m = answer(c);
                    if (kind == 2) m.op = hud::kOpErrorAck;
                    else { hud::put16(m.data, 180); hud::put16(m.data, 60); }
                    a.take(m, t + 5);
                } else {
                    const bool testAreaCmd = c.data.size() > 1 && (c.data[1] == 0x15 || c.data[1] == 0x16 || c.data[1] == 0x03);
                    a.take(answer(c, kind == 2 && testAreaCmd && c.fkt != 0x204 ? hud::kOpErrorAck : hud::kOpResultAck), t + 5);
                }
            }
            if (t == 12000) {
                if (i == hud::kTestFrame1) {
                    CHECK(pics == 2 && swapTo3 == 0);
                    CHECK(out.last(0x204, 0x15) > out.last(0xC05, 0x15) && out.v[out.last(0x204, 0x16)].data[2] == 1);
                } else {
                    CHECK(pics == 1 && swapTo3 == 1 && swapTo1 == 0);
                    CHECK(out.last(0x20E, 0x16) > out.last(0xC05, 0x15) && out.last(0x20E, 0x01) > out.last(0x20E, 0x16));
                    CHECK(out.last(0x204, 0x01) > out.last(0x20E, 0x01) && out.v[out.last(0x204, 0x01)].data[2] == 1);
                    CHECK(out.v[out.last(0x204, 0x02)].data[2] == 0 && out.v[out.last(0x204, 0x0F)].data[2] == 0);
                    CHECK(out.v[out.last(0x204, 0x12)].data[2] == 0 && out.v[out.last(0x204, 0x14)].data[2] == 0);
                }
            }
        }
        CHECK(a.state() == hud::App::kDrawing && a.gearDrawn() && a.terminal().foreign() == 0 && a.terminal().errors() == 0);
        CHECK(log.has("ticked") && log.has("commands confirmed") && log.has(kind ? "a guess, no size heard" : "180 x 60 (the cluster's size)"));
        CHECK(log.has("for area 15 refused, error 9: 0C 01") == (kind == 2));
        CHECK(log.has("for area 15 confirmed after") == (kind != 2));
        CHECK(out.last(0x220, 0x15) > out.last(0xC05, 0x15) && out.v[out.last(0x204, 0x15)].data[2] == 0);
        if (i == hud::kTestFrame3) CHECK(swapTo1 == 1 && out.v[out.last(0x204, 0x03)].data[2] == 0);
    }
    {   // test 2 (Frame 3): stop restores frame 3 -> frame 1
        Lines log; Sent out; hud::App a(drawing(), out, log); long long t = 0;
        a.setTest(hud::kTestFrame3, true); idle(a, t, 6000, 812, w, &out);
        CHECK(out.last(0x20E, 0x01) >= 0 && out.last(0x20E, 0x03) < 0);
        hud::World stop = w; stop.stop = true;
        a.step(stop, t);
        CHECK(a.state() == hud::App::kStopped && out.last(0x20E, 0x03) > out.last(0x20E, 0x01));
    }
    // test 2 cut off by an iDrive restart or a lost link: nothing is sent meanwhile, then the swap is undone once, first of
    // all, also when the HUD rpm was switched off or a stop was asked meanwhile. Still ticked (3): shown again after a rest
    for (int cut = 0; cut < 2; ++cut) for (int then = 0; then < 4; ++then) {
        Lines log; Sent out; hud::App a(drawing(), out, log); long long t = 0;
        a.setTest(hud::kTestFrame3, true); idle(a, t, 6000, 812, w, &out);
        CHECK(out.last(0x20E, 0x01) >= 0 && out.last(0x20E, 0x03) < 0);
        hud::World down = w; if (cut) down.linkUp = false; else down.hmiDown = true;
        const size_t before = out.v.size();
        idle(a, t, 8000, 812, down, &out);
        CHECK(out.v.size() == before && a.frameSwapped());     // the service keeps listening for the link while it is set
        if (then != 3) a.setTest(hud::kTestFrame3, false);
        if (then == 1) a.setDraw(false);
        hud::World back = w; back.stop = then == 2;
        a.step(back, t);
        CHECK(out.v.size() > before && out.v[before].fkt == 0x20E && out.v[before].data[1] == 0x03 && out.v[before].data[3] == 0x01);
        CHECK(out.v[out.last(0x204, 0x03)].data[2] == 0 && !a.frameSwapped());
        idle(a, t, 10500, 812, back, &out);                     // the rest of 3 s is not over
        size_t swaps = 0;
        for (size_t i = before; i < out.v.size(); ++i) if (out.v[i].fkt == 0x20E) ++swaps;
        CHECK(swaps == 1);
        idle(a, t, 16000, 812, back, &out);
        size_t undone = 0, again = 0;
        for (size_t i = before; i < out.v.size(); ++i) if (out.v[i].fkt == 0x20E) {
            if (out.v[i].data[1] == 0x03) ++undone;
            if (out.v[i].data[1] == 0x01) ++again;
        }
        CHECK(undone == 1 && again == (then == 3 ? 1u : 0u) && a.frameSwapped() == (then == 3));
        CHECK((a.state() == hud::App::kDrawing) == (then == 0 || then == 3));
    }
    {   // test 2 in an area too large for a picture: nothing swapped, so unticking swaps nothing back
        Lines log; Sent out; hud::App a(drawing(), out, log); long long t = 0; size_t seen = 0;
        a.setTest(hud::kTestFrame3, true);
        for (; t < 9000; t += 20) {
            if (t == 6000) a.setTest(hud::kTestFrame3, false);
            if (t % 100 == 0) a.take(rpm(812), t);
            a.step(w, t);
            for (; seen < out.v.size(); ++seen) {
                hud::In m = answer(out.v[seen]);
                if (out.v[seen].fkt == 0xC04) { hud::put16(m.data, 500); hud::put16(m.data, 300); }
                a.take(m, t + 5);
            }
        }
        CHECK(log.has("too large for one") && !a.frameSwapped() && out.count(hud::kTerminal, 0x20E) == 0);
        CHECK(a.state() == hud::App::kDrawing);
    }
    {   // a layout under test 2's picture goes on, and counts as drawn but in the second frame 1 is off
        Lines log; Sent out; hud::Options o = drawing(); o.gear = 'D';
        hud::App a(o, out, log); long long t = 0;
        idle(a, t, 4000, 812, w, &out);
        CHECK(a.sportDrawn());
        a.setTest(hud::kTestFrame3, true);
        while (t < 9000 && !a.framesToRestore()) idle(a, t, t + 20, 812, w, &out);
        CHECK(!a.frameSwapped() && !a.sportDrawn());
        idle(a, t, 9000, 812, w, &out);
        CHECK(a.frameSwapped() && a.sportDrawn() && !a.dialDrawn() && !a.gearDrawn());
        const size_t before = out.v.size();
        idle(a, t, 13000, 5000, w, &out);
        size_t shapes = 0;
        for (size_t i = before; i < out.v.size(); ++i) if (out.v[i].fkt == 0x21D) ++shapes;
        CHECK(shapes > 0 && a.frameSwapped());
        a.setTest(hud::kTestFrame3, false); idle(a, t, 14000, 812, w, &out);
        CHECK(!a.frameSwapped() && a.sportDrawn());
    }
    // a stop while a test only waits for the area's size: no swap that was never made is undone, 15 and 16 stay alone
    for (int i = 0; i < hud::kTestCount; ++i) {
        if (!hud::testUsesWide(i)) continue;
        Lines log; Sent out; hud::App a(drawing(), out, log); long long t = 0;
        idle(a, t, 2000, 812, w, &out);
        a.setTest(i, true);
        for (; t < 2500; t += 20) { if (t % 100 == 0) a.take(rpm(812), t); a.step(w, t); }   // no answer yet
        CHECK(out.last(hud::Terminal::kImageGetSize, 0x15) >= 0 && out.last(0xC05, 0x15) < 0);
        hud::World stop = w; stop.stop = true;
        a.step(stop, t);
        CHECK(a.state() == hud::App::kStopped && out.count(hud::kTerminal, 0x20E) == 0 && out.last(0x204, 0x15) < 0);
    }
    {   // test 1 unticked and ticked again at once: hidden for 3 s before it is shown again
        Lines log; Sent out; hud::App a(drawing(), out, log); long long t = 0;
        a.setTest(hud::kTestFrame1, true); idle(a, t, 5000, 812, w, &out);
        a.setTest(hud::kTestFrame1, false); idle(a, t, 5400, 812, w, &out);
        a.setTest(hud::kTestFrame1, true);
        const size_t before = out.count(hud::kTerminal, 0xC05);
        idle(a, t, 8000, 812, w, &out);
        CHECK(before == 2 && out.count(hud::kTerminal, 0xC05) == 2 && out.v[out.last(0x204, 0x15)].data[2] == 0);
        idle(a, t, 11000, 812, w, &out);
        CHECK(out.count(hud::kTerminal, 0xC05) == 4 && out.v[out.last(0x204, 0x15)].data[2] == 1);
    }
    {   // test 3: read-only C04 sweep across 01..3F on 82/00 plus 0x15 on 82/02
        Lines log; Sent out; hud::App a(drawing(), out, log); long long t = 0; size_t seen = 0;
        size_t scanned00 = 0, scanned02 = 0;
        for (; t < 12000; t += 20) {
            if (t == 2000) a.setTest(hud::kTestScan, true);
            if (t % 100 == 0) a.take(rpm(1200), t);
            a.step(w, t);
            for (; seen < out.v.size(); ++seen) {
                const hud::Out& c = out.v[seen];
                if (c.fkt == 0xC04 && c.inst == 0) {
                    ++scanned00;
                    const unsigned area = c.data[1];
                    hud::In m = answer(c);
                    if (area == 0x15 || area == 0x16) { hud::put16(m.data, 286); hud::put16(m.data, 150); }
                    else if (area <= 0x14) { hud::put16(m.data, 0); hud::put16(m.data, 0); }
                    else if (area < 0x30) { m.op = hud::kOpErrorAck; m.data.push_back(0x05); }
                    else { m.op = hud::kOpError; m.data.clear(); m.data.push_back(0x05); }
                    a.take(m, t + 5);
                } else if (c.fkt == 0xC04 && c.inst == hud::kScanHudInst) {
                    ++scanned02;
                    hud::In m = answer(c, hud::kOpError); m.inst = hud::kScanHudInst; m.data.clear(); m.data.push_back(0x01);
                    a.take(m, t + 5);
                } else a.take(answer(c), t + 5);
            }
        }
        CHECK(scanned00 == 0x3F && scanned02 == 1);
        CHECK(a.state() == hud::App::kDrawing && a.terminal().errors() == 0 && a.terminal().foreign() == 0);
        CHECK(log.has("82/00 area 15 is 286 x 150") && log.has("82/00 area 16 is 286 x 150"));
        CHECK(log.has("scan 01..3F: 2 sized (15 16), 20 zero") && log.has("41 refused, 0 silent; 82/02 refused (01)"));
    }
    {   // test 2 unticked during its 1 s pre-swap wait: no swap is undone and frame 1 is restored
        Lines log; Sent out; hud::App a(drawing(), out, log); long long t = 0;
        idle(a, t, 2000, 812, w, &out);
        a.setTest(hud::kTestFrame3, true);
        idle(a, t, 4000, 812, w, &out);   // C05 sent around 3700 ms, still inside 1 s pause
        CHECK(out.last(0xC05, 0x15) >= 0 && out.count(hud::kTerminal, 0x20E) == 0 && !a.frameSwapped());
        a.setTest(hud::kTestFrame3, false);
        idle(a, t, 4500, 812, w, &out);
        CHECK(out.count(hud::kTerminal, 0x20E) == 0 && !a.frameSwapped());
        CHECK(out.v[out.last(0x204, 0x01)].data[2] == 1 && out.v[out.last(0x204, 0x15)].data[2] == 0);
    }
    {   // test 2's picture shows: the rpm under it goes on, frame 3's own unit and bar stay hidden over a refresh
        Lines log; Sent out; hud::App a(drawing(), out, log); long long t = 0;
        a.setTest(hud::kTestFrame3, true); idle(a, t, 6000, 812, w, &out);
        CHECK(a.frameSwapped());
        const size_t before = out.v.size();
        idle(a, t, 10000, 2500, w, &out);
        size_t rpms = 0; bool own = false, over = false;
        for (size_t i = before; i < out.v.size(); ++i) {
            const hud::Out& c = out.v[i];
            if (c.data.size() < 2) continue;
            if (c.data[1] == hud::kF15.dist && c.fkt != 0x204) ++rpms;
            if (c.fkt == 0x204 && c.data[2] && (c.data[1] == 0x0F || c.data[1] == 0x12 || c.data[1] == 0x14)) own = true;
            if (c.fkt == 0x204 && c.data[2] && c.data[1] == 0x03) over = true;
        }
        CHECK(rpms >= 2 && !own && over);
        a.setTest(hud::kTestFrame3, false); idle(a, t, 11000, 2500, w, &out);
        CHECK(out.v[out.last(0x204, 0x14)].data[2] == 1 && out.v[out.last(0x204, 0x0F)].data[2] == 1);
    }
    cutFrameTest();
    {   // all three ticked at once on a slow bus, then stop: queue stays bounded, no collision on 15/16
        Lines log; SlowSent out; hud::Options o = drawing(); o.gear = 'C';
        hud::App a(o, out, log); long long t = 0;
        for (int i = 0; i < hud::kTestCount; ++i) a.setTest(i, true);
        for (; t < 20000; t += 5) {
            if (t % 15 == 0 && out.queued) --out.queued;
            if (t % 100 == 0) a.take(rpm(800 + int(t % 3000)), t);
            if (t % 20 == 0) a.step(w, t);
        }
        hud::World stop = w; stop.stop = true;
        a.step(stop, t);
        printf("three area tests: at most %u waiting\n", out.most);
        CHECK(out.most < 100 && a.state() == hud::App::kStopped);
        CHECK(out.last(0x220, 0x15) > out.last(0xC05, 0x15) && out.v[out.last(0x204, 0x15)].data[2] == 0);
    }
}

// a bus that takes 200 ms a command: the newest rpm goes out, old ones do not pile up, and hiding is never crowded out
void slowBus() {
    Lines log; SlowSent out;
    hud::App a(drawing(), out, log);
    long long t = 0;
    hud::World nav = up(); nav.navActive = true;
    for (; t < 300000; t += 20) {
        if (t % 200 == 0 && out.queued) --out.queued;
        if (t % 100 == 0) a.take(rpm(800 + int(t / 100 % 200) * 10), t);
        a.step(t % 30000 < 20000 ? up() : nav, t);     // a route now and then: hidden and shown again
    }
    CHECK(out.most < 64);
    CHECK(out.count(hud::kTerminal, 0x227) > 50);      // and it still draws
    for (; out.queued || a.state() != hud::App::kDrawing; t += 20) {   // the queue empties
        if (t % 200 == 0 && out.queued) --out.queued;
        if (t % 100 == 0) a.take(rpm(1230), t);
        a.step(up(), t);
        if (t > 400000) break;
    }
    for (const long long end = t + 5000; t < end; t += 20) {
        if (out.queued) --out.queued;
        if (t % 100 == 0) a.take(rpm(1230), t);
        a.step(up(), t);
    }
    CHECK(out.latin1(hud::kF15.dist) == "1230" && a.shown());
    hud::World stop = up(); stop.stop = true;
    a.step(stop, t);
    CHECK(a.state() == hud::App::kStopped);
    CHECK(out.last(0x204, hud::kF15.area) == int(out.v.size()) - 1);
}

void othersDraw() {
    Lines log; Sent out;
    hud::App a(drawing(), out, log);
    long long t = 0;
    idle(a, t, 1000, 812, up(), &out);
    const size_t drawn = out.v.size();
    // the iDrive navigation draws: polygons and a buffer swap that are not ours
    a.take(foreign(0x21D, 0x04), t); a.take(foreign(0x21D, 0x04), t + 10);
    a.take(foreign(0x20E, 0x04), t + 20); a.take(foreign(0x227, 0x13), t + 30);
    t += 40;
    a.step(up(), t);
    CHECK(a.state() == hud::App::kAside && std::string(a.why()) == "someone else draws");
    CHECK(log.has("someone else draws in the HUD"));
    const size_t quiet = out.v.size();
    CHECK(quiet == drawn);                            // the fields are theirs: not hidden
    idle(a, t, t + 19000, 812, up(), &out);
    CHECK(out.v.size() == quiet);                     // 20 s after their last drawing
    idle(a, t, t + 2000, 812, up(), &out);
    CHECK(a.state() == hud::App::kDrawing);
    // our own bar results heard twice (two receivers) are still ours, not someone drawing
    for (int i = 0; i < 20; ++i, t += 200) {
        a.take(rpm(900 + i * 50), t); a.step(up(), t);
        const int b = out.last(0x227, hud::kF15.bar);
        if (b >= 0) { a.take(answer(out.v[b]), t + 5); a.take(answer(out.v[b]), t + 6); }
        a.take(rpm(900 + i * 50), t + 100); a.step(up(), t + 100);
    }
    CHECK(a.state() == hud::App::kDrawing);
    // pictures count too: iDrive's of a junction, or nbt-aacp's speed limit sign. One or two alone do not
    a.take(foreign(0xC05, 0x15), t); a.take(foreign(0xC05, 0x16), t + 10);
    idle(a, t, t + 4000, 812, up(), &out);
    CHECK(a.state() == hud::App::kDrawing);
    a.take(foreign(0xC05, 0x15), t); a.take(foreign(0x20E, 0x16), t + 10);
    a.take(foreign(0xC05, 0x16), t + 20); a.take(foreign(0x20E, 0x15), t + 30);
    t += 40; a.step(up(), t);
    CHECK(a.state() == hud::App::kAside && std::string(a.why()) == "someone else draws");
    idle(a, t, t + 21000, 812, up(), &out);
    CHECK(a.state() == hud::App::kDrawing);
    // a single stray foreign result changes nothing
    a.take(foreign(0x21D, 0x04), t);
    idle(a, t, t + 500, 812, up(), &out);
    CHECK(a.state() == hud::App::kDrawing);
}

void refused() {
    Lines log; Sent out;
    hud::App a(drawing(), out, log);
    long long t = 0;
    // the cluster refuses everything (an F15 whose 6WA has other areas, say)
    size_t answered = 0;
    for (; t < 2000; t += 20) {
        if (t % 100 == 0) a.take(rpm(812), t);
        a.step(up(), t);
        for (; answered < out.v.size(); ++answered) a.take(answer(out.v[answered], hud::kOpErrorAck), t + 5);
    }
    CHECK(a.state() == hud::App::kAside && std::string(a.why()) == "the cluster refuses our commands");
    CHECK(log.has("cluster refused our"));
    size_t quiet = out.v.size();
    for (; t < 4000; t += 20) { if (t % 100 == 0) a.take(rpm(812), t); a.step(up(), t); }
    CHECK(out.v.size() == quiet);
    // nothing was ever confirmed, so the cluster may not be ready yet: tried again three times, 5 s apart, then no more
    for (; t < 40000; t += 20) {
        if (t % 100 == 0) a.take(rpm(812), t);
        a.step(up(), t);
        for (; answered < out.v.size(); ++answered) a.take(answer(out.v[answered], hud::kOpErrorAck), t + 5);
        if (t == 25000) quiet = out.v.size();
    }
    CHECK(log.has("tried again (3 of 3)") && out.v.size() == quiet && a.code() == hud::kCodeRefused);
    // switched off and on again: one more try, which works once the cluster takes the commands
    a.setDraw(false); idle(a, t, t + 1000, 812, up(), &out);
    CHECK(out.v.size() == quiet && a.state() == hud::App::kListening);
    a.setDraw(true); idle(a, t, t + 2000, 812, up(), &out);
    CHECK(a.state() == hud::App::kDrawing && a.code() == hud::kCodeDrawing && out.v.size() > quiet);
}

// right after the car's start the cluster is not ready: it refuses, or says nothing, and then it is there
void clusterWakesLate() {
    {
        Lines log; Sent out;
        hud::App a(drawing(), out, log);
        long long t = 0;
        size_t answered = 0;
        for (; t < 3000; t += 20) {
            if (t % 100 == 0) a.take(rpm(812), t);
            a.step(up(), t);
            for (; answered < out.v.size(); ++answered) a.take(answer(out.v[answered], hud::kOpErrorAck), t + 5);
        }
        CHECK(a.code() == hud::kCodeRefused);
        idle(a, t, 8000, 812, up(), &out);           // without a switch off and on
        CHECK(a.code() == hud::kCodeDrawing && log.has("tried again (1 of 3)") && !log.has("(2 of 3)"));
        // confirmed once: from now on a refusal stands
        answered = out.v.size();
        const long long until = t + 12000;
        for (int i = 0; t < until; t += 20, ++i) {
            if (t % 100 == 0) a.take(rpm(800 + i), t);
            a.step(up(), t);
            for (; answered < out.v.size(); ++answered) a.take(answer(out.v[answered], hud::kOpErrorAck), t + 5);
        }
        CHECK(a.code() == hud::kCodeRefused && !log.has("(2 of 3)"));
    }
    {
        Lines log; Sent out;
        hud::App a(drawing(), out, log);
        a.setGear('A');
        hud::World w = up(); w.gear = 3;
        long long t = 0;
        idle(a, t, 4000, 812, w);                    // everything up to here may be lost
        const size_t before = out.v.size();
        idle(a, t, 8000, 812, w, &out);
        CHECK(out.last(0x210, hud::kF15.unit) > int(before) && out.latin1(hud::kF15.unit) == "rpm");
        CHECK(out.last(0x210, hud::kF15.street) > int(before) && out.street() == "P");
        const size_t units = out.count(hud::kTerminal, 0x210);
        idle(a, t, 8400, 812, w, &out);
        CHECK(a.code() == hud::kCodeDrawing && out.count(hud::kTerminal, 0x210) <= units + 2);   // said once, not over and over
    }
}

void staleAndDown() {
    Lines log; Sent out;
    hud::App a(drawing(), out, log);
    long long t = 0;
    idle(a, t, 1000, 812, up(), &out);
    for (int i = 0; i < 60; ++i, t += 20) a.step(up(), t);   // the engine speed stops coming
    CHECK(a.state() == hud::App::kAside && std::string(a.why()) == "rpm not fresh");
    CHECK(out.last(0x204, hud::kF15.area) == int(out.v.size()) - 1);
    idle(a, t, t + 500, 812, up(), &out);
    CHECK(a.state() == hud::App::kDrawing);
    // iDrive restarts: nothing is sent, not even the hide
    hud::World down = up(); down.hmiDown = true;
    const size_t before = out.v.size();
    idle(a, t, t + 2000, 812, down, &out);
    CHECK(out.v.size() == before && std::string(a.why()) == "iDrive is restarting");
}

void stops() {
    Lines log; Sent out;
    hud::App a(drawing(), out, log);
    long long t = 0;
    idle(a, t, 1000, 812, up(), &out);
    hud::World stop = up(); stop.stop = true;
    a.step(stop, t);
    CHECK(a.state() == hud::App::kStopped);
    CHECK(out.last(0x204, hud::kF15.area) == int(out.v.size()) - 1);
    const size_t after = out.v.size();
    idle(a, t, t + 3000, 812, up(), &out);
    CHECK(out.v.size() == after);                     // stopped stays stopped
}

void guidanceActive() {
    Lines log; Sent out;
    hud::Options o = drawing(); o.guidanceActive = true;
    hud::App a(o, out, log);
    long long t = 0;
    idle(a, t, 1000, 812, up(), &out);
    CHECK(out.count(hud::kNavStd, 0x276) == 1);
    for (size_t i = 0; i < out.v.size(); ++i)
        if (out.v[i].fblock == hud::kNavStd) CHECK(out.v[i].op == hud::kOpStatus && out.v[i].varTag == 2 && out.v[i].data[0] == 1);
    hud::World nav = up(); nav.navActive = true;
    idle(a, t, t + 3200, 812, nav, &out);             // nobody drew for 3 s
    CHECK(out.count(hud::kNavStd, 0x276) == 2 && out.v.back().data[0] == 0);
    // after the iDrive navigation drew, our hide leaves its "guidance active" alone
    idle(a, t, t + 6000, 812, up(), &out);
    a.take(foreign(0x21D, 4), t); a.take(foreign(0x21D, 4), t); a.take(foreign(0x21D, 4), t); a.take(foreign(0x20E, 4), t);
    idle(a, t, t + 200, 812, up(), &out);
    CHECK(out.count(hud::kNavStd, 0x276) == 3);       // the 01 at the second show, no 00 after the iDrive drawing
    CHECK(log.has("route guidance active stays"));
}

void asksForRpm() {
    Lines log; Sent out;
    hud::Options o; o.getRpm = true;
    hud::App a(o, out, log);
    long long t = 0;
    for (; t < 100000; t += 20) {
        if (t % 100 == 0) a.take(status(0xCA1, 0x200C, std::vector<uint8_t>(10, 1)), t);
        a.step(up(), t);
    }
    CHECK(out.count(hud::kVehicle, hud::kEngineSpeed2) == 3);
    CHECK(out.v[0].dst == 0x3002 && out.v[0].op == hud::kOpGet && out.v[0].data.empty());
    CHECK(log.has("asked 3002 for EngineSpeed2 (read-only Get 1 of 3)"));
    // once the rpm comes, no more asking; and listening alone sends nothing else
    for (size_t i = 0; i < out.v.size(); ++i) CHECK(out.v[i].fblock == hud::kVehicle);
}

void noAnswer() {
    Lines log; Sent out;
    hud::App a(drawing(), out, log);
    long long t = 0;
    idle(a, t, 1000, 812, up());                      // nobody answers
    CHECK(a.state() == hud::App::kDrawing && a.code() == hud::kCodeStarting);   // not "showing" yet
    idle(a, t, 6000, 812, up());
    CHECK(a.state() == hud::App::kDrawing && a.code() == hud::kCodeNoAnswer);
    CHECK(a.status(t).compare(0, 8, "code=12 ") == 0 && log.has("has not answered our commands"));
    const size_t before = out.v.size();
    idle(a, t, 10000, 812, up());
    CHECK(out.v.size() > before);                     // still drawing: the HUD may show it all the same
    idle(a, t, 14000, 812, up(), &out);               // the cluster is there after all
    CHECK(a.code() == hud::kCodeDrawing && log.has("the cluster answers our commands"));
    idle(a, t, 17000, 812, up());                     // silent again, but not for 5 s yet
    CHECK(a.code() == hud::kCodeDrawing);
    idle(a, t, 20000, 812, up());
    CHECK(a.code() == hud::kCodeNoAnswer);
    // after making way for the phone an old answer does not count
    hud::World nav = up(); nav.navActive = true;
    idle(a, t, 20500, 812, nav, &out);
    idle(a, t, 26500, 812, up());
    CHECK(a.code() == hud::kCodeStarting);
}

void clusterElsewhere() {
    Lines log; Sent out;
    hud::App a(drawing(), out, log);
    hud::In hello = foreign(0xC01, 0); hello.src = 0x0102; hello.op = hud::kOpStatus;
    hello.data[0] = 0x40;
    a.take(hello, 0);
    long long t = 0;
    idle(a, t, 1000, 812, up());
    CHECK(log.has("cluster answers from 0102") && log.has("HUD state C01 = 4000: HUD on"));
    CHECK(!out.v.empty() && out.v.back().dst == 0x0102);
    // HUD switched off in iDrive (bit 0x4000 cleared): steps aside with kCodeHudOff, resumes when switched back on
    hello.data[0] = 0x00;
    a.take(hello, t);
    idle(a, t, t + 500, 812, up());
    CHECK(a.state() == hud::App::kAside && std::string(a.why()) == "HUD is switched off" && a.code() == hud::kCodeHudOff);
    hello.data[0] = 0x40;
    a.take(hello, t);
    idle(a, t, t + 500, 812, up());
    CHECK(a.state() == hud::App::kDrawing);
    // link drop or iDrive restart clears hudOff so it cannot stay stuck if C01 is not sent again
    hello.data[0] = 0x00;
    a.take(hello, t);
    idle(a, t, t + 500, 812, up());
    CHECK(a.code() == hud::kCodeHudOff);
    // somebody draws while it is off: their fields are left alone
    const size_t before = out.v.size();
    for (int i = 0; i < 5; ++i) { hud::In m = foreign(0x21D, 0x04); m.src = 0x0102; a.take(m, t); }
    idle(a, t, t + 500, 812, up());
    CHECK(a.code() == hud::kCodeOthers && out.v.size() == before);
    idle(a, t, t + 30000, 812, up());
    CHECK(a.code() == hud::kCodeHudOff);
    hud::World down = up(); down.linkUp = false;
    idle(a, t, t + 500, 812, down);
    idle(a, t, t + 1000, 812, up());
    CHECK(a.state() == hud::App::kDrawing);
}

// the draw guard (draw_guard.hpp) in a folder of its own
struct GuardFolder {
    char dir[64];
    std::string draw, attempt, proven;
    hud::DrawPaths paths;
    std::string attemptTmp, provenTmp;
    GuardFolder() {
        snprintf(dir, sizeof dir, "/tmp/nbthud-guard-XXXXXX");
        if (!mkdtemp(dir)) dir[0] = 0;
        draw = std::string(dir) + "/draw"; attempt = std::string(dir) + "/draw-attempt";
        proven = std::string(dir) + "/draw-proven";
        attemptTmp = attempt + ".tmp"; provenTmp = proven + ".tmp";
        const hud::DrawPaths p = {dir, draw.c_str(), attempt.c_str(), attemptTmp.c_str(), proven.c_str(), provenTmp.c_str()};
        paths = p;
    }
    ~GuardFolder() {
        unlink(draw.c_str()); unlink(attempt.c_str()); unlink(proven.c_str());
        unlink(attemptTmp.c_str()); unlink(provenTmp.c_str()); rmdir(dir);
    }
    static bool there(const std::string& f) { return access(f.c_str(), F_OK) == 0; }
    void touch(const std::string& f) { FILE* x = fopen(f.c_str(), "w"); if (x) fclose(x); }
};

void drawGuard() {
    {   // the drawn gear has a guard of its own: the rpm alone does not mark it, and without its mark no gear is drawn
        GuardFolder g;
        g.touch(g.draw);
        hud::DrawGuard guard(g.paths);
        CHECK(guard.start() == hud::DrawGuard::kFresh);
        const hud::DrawPaths nowhere = {"/tmp/nbthud-none", "/tmp/nbthud-none/a", "/tmp/nbthud-none/b", "/tmp/nbthud-none/c",
                                        "/tmp/nbthud-none/d", "/tmp/nbthud-none/e"};
        hud::DrawGuard broken(nowhere);
        for (int kind = 0; kind < 2; ++kind) {
            Lines log; Sent out; hud::Options o = drawing(); o.gear = 'B';
            hud::App a(o, out, log); long long t = 0;
            a.setGearGuard(kind ? &broken : &guard);
            hud::World w = up();
            idle(a, t, 2000, 812, w, &out);
            if (!kind) CHECK(!GuardFolder::there(g.attempt));          // no gear known yet: the rpm only
            w.gear = 8; idle(a, t, 4000, 812, w, &out);
            CHECK(a.gearDrawn() == !kind && (out.count(hud::kTerminal, 0x21D) != 0) == !kind && a.state() == hud::App::kDrawing);
            if (!kind) CHECK(GuardFolder::there(g.attempt));
            else CHECK(log.has("gear-attempt could not be written"));
        }
        {   // the dial's guard is its own too: nothing drawn without its mark, and the bar stays
            Lines log; Sent out; hud::Options o = drawing(); o.gear = 'C';
            hud::App a(o, out, log); long long t = 0;
            a.setGearGuard(&guard); a.setDialGuard(&broken);
            hud::World w = up(); w.gear = 8;
            idle(a, t, 4000, 812, w, &out);
            CHECK(!a.dialDrawn() && out.count(hud::kTerminal, 0x21D) == 0 && barShown(out) && log.has("dial-attempt could not"));
        }
        for (int kind = 0; kind < 2; ++kind) {   // so is Sport's: a dial that is proven does not let it draw
            GuardFolder dial, own;
            dial.touch(dial.draw); dial.touch(dial.proven); own.touch(own.draw);
            hud::DrawGuard proven(dial.paths), fresh(own.paths);
            CHECK(proven.start() == hud::DrawGuard::kProven && fresh.start() == hud::DrawGuard::kFresh);
            Lines log; Sent out; hud::Options o = drawing(); o.gear = 'D';
            hud::App a(o, out, log); long long t = 0;
            a.setDialGuard(&proven); a.setSportGuard(kind ? &broken : &fresh);
            hud::World w = up(); w.gear = 8;
            idle(a, t, 4000, 812, w, &out);
            CHECK(a.sportDrawn() == !kind && !a.dialDrawn() && a.state() == hud::App::kDrawing);
            if (!kind) {
                CHECK(GuardFolder::there(own.attempt) && !GuardFolder::there(dial.attempt));
                bool proved = false;                                   // 2 minutes of Sport prove Sport
                for (long long s = 0; s <= 121000; s += 1000) proved = fresh.tick(a.sportDrawn(), t + s) || proved;
                CHECK(proved && GuardFolder::there(own.proven) && !GuardFolder::there(own.attempt));
                continue;
            }
            CHECK(out.count(hud::kTerminal, 0x21D) == 0 && barShown(out) && log.has("sport-attempt could not"));
            a.setGear('C');                                            // the dial has its own proof and still draws
            idle(a, t, 6000, 812, w, &out);
            CHECK(a.dialDrawn() && !a.sportDrawn());
        }
        hud::DrawGuard next(g.paths);                                  // the head unit did not survive it
        CHECK(next.start() == hud::DrawGuard::kTripped && !GuardFolder::there(g.draw));
    }
    {   // a fresh install: the mark goes down before the first command, and 2 minutes of drawing prove it
        GuardFolder g;
        CHECK(g.dir[0]);
        g.touch(g.draw);
        hud::DrawGuard guard(g.paths);
        CHECK(guard.start() == hud::DrawGuard::kFresh && GuardFolder::there(g.draw));
        Lines log; Sent out;
        hud::App a(drawing(), out, log);
        a.setGuard(&guard);
        long long t = 0;
        idle(a, t, 1000, 812, up(), &out);
        CHECK(a.state() == hud::App::kDrawing && GuardFolder::there(g.attempt) && guard.armed());
        bool proved = false;
        for (; t < 125000; t += 20) {
            if (t % 100 == 0) a.take(rpm(812), t);
            a.step(up(), t);
            proved = guard.tick(a.state() == hud::App::kDrawing, t) || proved;
        }
        CHECK(proved && guard.proven() && GuardFolder::there(g.proven) && !GuardFolder::there(g.attempt));
        // the next start draws without a mark
        hud::DrawGuard next(g.paths);
        CHECK(next.start() == hud::DrawGuard::kProven && next.open() && !GuardFolder::there(g.attempt));
    }
    {   // the head unit went down while drawing: the next start switches the HUD rpm off
        GuardFolder g;
        g.touch(g.draw); g.touch(g.attempt);
        hud::DrawGuard guard(g.paths);
        CHECK(guard.start() == hud::DrawGuard::kTripped);
        CHECK(!GuardFolder::there(g.draw) && !GuardFolder::there(g.attempt));
        // switched on again: one more try, with a new mark
        CHECK(guard.open() && GuardFolder::there(g.attempt));
    }
    {   // switched off by hand before the proof: nothing to switch off, the attempt is cleared
        GuardFolder g;
        g.touch(g.attempt);
        hud::DrawGuard guard(g.paths);
        CHECK(guard.start() == hud::DrawGuard::kCleared && !GuardFolder::there(g.attempt));
    }
    {   // aside time does not count towards the proof, and listening alone writes no mark
        GuardFolder g;
        hud::DrawGuard guard(g.paths);
        CHECK(guard.start() == hud::DrawGuard::kFresh);
        Lines log; Sent out;
        hud::App a(hud::Options(), out, log);
        a.setGuard(&guard);
        long long t = 0;
        idle(a, t, 5000, 812, up());
        CHECK(!GuardFolder::there(g.attempt) && out.v.empty());
        for (long long s = 0; s < 300000; s += 1000) CHECK(!guard.tick(false, s));
        CHECK(guard.drawnMs() == 0);
    }
    {   // a mark that cannot be written: the HUD stays empty
        GuardFolder g;
        const hud::DrawPaths bad = {"/nonexistent-nbthud", g.draw.c_str(), "/nonexistent-nbthud/draw-attempt",
                                    "/nonexistent-nbthud/draw-attempt.tmp", "/nonexistent-nbthud/draw-proven",
                                    "/nonexistent-nbthud/draw-proven.tmp"};
        hud::DrawGuard guard(bad);
        guard.start();
        Lines log; Sent out;
        hud::App a(drawing(), out, log);
        a.setGuard(&guard);
        long long t = 0;
        idle(a, t, 3000, 812, up());
        CHECK(a.state() == hud::App::kListening && log.has("draw-attempt could not be written"));
        CHECK(a.guardFailed());                                        // main.cpp then removes the draw file
        for (size_t i = 0; i < out.v.size(); ++i) CHECK(out.v[i].fblock != hud::kTerminal);
        // switched on again: the mark is tried once more, and still nothing is drawn without it
        const size_t lines = log.v.size();
        a.setDraw(false); idle(a, t, t + 1000, 812, up());
        a.setDraw(true); idle(a, t, t + 1000, 812, up());
        size_t tries = 0;
        for (size_t i = lines; i < log.v.size(); ++i) if (log.v[i].find("draw-attempt could not") != std::string::npos) ++tries;
        CHECK(tries == 1 && a.state() == hud::App::kListening && out.count(hud::kTerminal, 0x204) == 0);
        GuardFolder good;                                              // flash can be written again: it draws
        hud::DrawGuard works(good.paths);
        works.start();
        a.setGuard(&works);
        a.setDraw(false); idle(a, t, t + 1000, 812, up());
        a.setDraw(true); idle(a, t, t + 1000, 812, up());
        CHECK(a.state() == hud::App::kDrawing && GuardFolder::there(good.attempt));
    }
}

// the dial on a cluster that takes nothing without confirmation: its errors 04, one byte each and late, are about the
// form, so the dial stays; and its confirmed shapes hold nbt_cluster off as the bar does
void dialConfirmed() {
    hud::World w = up(); w.gear = 8;
    {
        Lines log; Sent out; hud::Options o = drawing(); o.gear = 'C';
        hud::App a(o, out, log); long long t = 0;
        std::vector<std::pair<long long, hud::In> > due;
        size_t seen = 0;
        for (; t < 30000; t += 20) {
            if (t % 100 == 0) a.take(rpm(1000 + int(t / 200 % 20) * 200), t);
            a.step(w, t);
            for (; seen < out.v.size(); ++seen) {
                hud::In m = answer(out.v[seen]);
                const bool start = out.v[seen].op == hud::kOpStart;
                if (start) { m.op = hud::kOpError; m.data.assign(1, 0x04); }
                due.push_back(std::make_pair(t + (start ? 1500 : 200), m));
            }
            for (size_t i = 0; i < due.size(); ++i) if (due[i].first == t) a.take(due[i].second, t);
        }
        CHECK(a.confirm() == hud::kConfirmNeeded && a.dialDrawn() && !log.has("refuses the dial's shapes"));
        CHECK(a.terminal().foreign() == 0 && a.terminal().shapeErrors() == 0 && a.state() == hud::App::kDrawing);
    }
    {
        Lines log; Sent out; hud::Options o = drawing(); o.gear = 'C'; o.barAck = true;
        hud::App a(o, out, log); long long t = 0;
        for (int i = 0; i < 25; ++i) idle(a, t, t + 200, 1000 + i * 200, w, &out);
        hud::World nav = w; nav.navActive = true;
        idle(a, t, t + 1000, 3000, nav, &out);
        CHECK(log.has("HUD: Route start"));
    }
}

void smallThings() {
    {   // a line with a mistake changes nothing
        hud::Options o; std::string why;
        CHECK(!hud::parseOptionLine("--get-rpm --max-rpm 99", o, why) && !o.getRpm && o.maxRpm == 6000);
    }
    {   // somebody else's error is not counted as ours; a text's two answers to us are two, its copy for another is none
        Lines log; hud::Terminal term;
        hud::In other = foreign(0x210, 0x10); other.op = hud::kOpError; other.data.assign(1, 0x0C);
        term.take(other, 0, log);
        CHECK(term.errors() == 0 && log.v.empty());
        const hud::Out wide = hud::textUtf16(0x0101, 0x10, "1"), narrow = hud::textLatin1(0x0101, 0x10, "1");
        term.sent(wide, 100); term.sent(narrow, 100);
        term.take(answer(wide), 200, log); term.take(answer(narrow), 201, log);
        hud::In copy = answer(narrow); copy.dst = 0x2021;
        term.take(copy, 202, log);
        CHECK(term.acks() == 2 && term.foreign() == 0);
    }
    {   // the receiver EngineSpeed2 was counted for goes away: counted for another one
        Lines log; hud::VehicleFeed feed;
        feed.take(rpm(800), 0, log); feed.take(rpm(800, 0x2021), 0, log);
        feed.take(rpm(900, 0x2021), 100, log);
        CHECK(feed.rpm() == 800 && feed.rpmCount() == 1);
        feed.take(rpm(1000, 0x2021), 600, log);
        CHECK(feed.rpm() == 1000 && feed.rpmMs() == 600 && feed.rpmCount() == 2);
    }
    {   // the wall clock set back: the route is not over for that
        hud::NavSeen nav;
        CHECK(nav.take(true, 10000, 0));
        CHECK(nav.take(false, 6400, 100) && nav.take(false, 6405, 5100) && nav.take(true, 6406, 5900));
        CHECK(!nav.take(false, 6420, 20000));              // ended by itself: at once
        CHECK(!nav.take(false, 100, 21000));               // nothing to hold
        CHECK(nav.take(true, 110, 22000) && !nav.take(false, 111, 23000));   // refreshed since: an end at once
    }
}

}

int main() {
    dialConfirmed();
    smallThings();
    decoding();
    options();
    listenOnly();
    drawSwitch();
    noEngineSpeed();
    drawsTheRpm();
    stepsAside();
    handsOver();
    routeStart();
    barForms();
    gears();
    dial();
    sport();
    slowBus();
    areaTest();
    navLog();
    navLogLong();
    pictures();
    othersDraw();
    refused();
    clusterWakesLate();
    staleAndDown();
    stops();
    guidanceActive();
    asksForRpm();
    noAnswer();
    clusterElsewhere();
    drawGuard();
    printf("%d nbt-hud checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
