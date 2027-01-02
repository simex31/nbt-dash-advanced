// SPDX-License-Identifier: GPL-3.0-only
// PC tests of which cluster nbt-hud takes the car's for (apps/nbt-hud/cluster.hpp) and what it then sends: every kind of
// cluster in tests/hud_cars.hpp, and the owner's F15 byte for byte as release 0.7.3. Run by tools/run_tests.sh.
#include "apps/nbt-hud/cluster_store.hpp"
#include "apps/nbt-hud/hud.hpp"
#include "tests/hud_cars.hpp"
#include <stdlib.h>
#include <unistd.h>

using namespace cars;

namespace {

int g_checks = 0, g_failed = 0;
#define CHECK(c) do { ++g_checks; if (!(c)) { ++g_failed; printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

hud::Options on(char gear = 0) { hud::Options o; o.draw = true; o.gear = gear; return o; }
const hud::Cluster kNone;

void freshF15(hud::App& a) { a.recognise(kNone, false, 0); }
void knownF15(hud::App& a) { a.recognise(hud::Cluster(hud::k6waFull, false, true), true, 0); }

// release 0.7.3's own output (tests/hud_f15_drive.hpp): with the questions left out the car gets the same bytes in the same order
void f15AsBefore() {
    FILE* const f = fopen("tests/hud-f15-0.7.3.txt", "r");
    CHECK(f != 0);
    if (!f) return;
    char line[512];
    for (int i = 0; i < f15::kDrives; ++i) {
        int number = -1; unsigned count = 0;
        CHECK(fgets(line, sizeof line, f) && sscanf(line, "drive %d %u", &number, &count) == 2 && number == i);
        std::vector<std::string> was;
        for (unsigned k = 0; k < count && fgets(line, sizeof line, f); ++k) { was.push_back(line); was.back().erase(was.back().size() - 1); }
        void (*const ready[])(hud::App&) = {freshF15, knownF15, 0};
        for (int r = 0; r < 3; ++r) {
            const std::vector<std::string> is = f15::drive(f15::designOf(i), f15::barAckOf(i), ready[r]);
            CHECK(is.size() == was.size());
            size_t at = 0;
            while (at < is.size() && at < was.size() && is[at] == was[at]) ++at;
            CHECK(at == was.size());
            if (at != was.size()) printf("  drive %d, %d: command %u is not what 0.7.3 sent\n", i, r, unsigned(at));
        }
    }
    CHECK(!fgets(line, sizeof line, f));
    fclose(f);
}

void storedLines() {
    for (int t = 1; t < hud::kClusterTypes; ++t) for (int k = 0; k < 4; ++k) {
        const hud::Cluster c(hud::ClusterType(t), k & 1, k & 2), d = hud::parseCluster(hud::clusterLine(c));
        CHECK(d.sameAs(c) && d.wide == c.wide && hud::clusterLine(c).size() < 60);
    }
    static const char* const bad[] = {"", "\n", "6wa\n", "6wa-full", "6wa-full tx5\n", "6wa-fullx\n", "6wa-full tx"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) CHECK(hud::parseCluster(bad[i]).type == hud::kClusterUnknown);
    // the function lists: the owner's as logged, and each beginning; cut or empty ones have none
    hud::Out ask = hud::question(0x0101, hud::kFunctionList, 0, 0, false); hud::In list;
    CHECK(f15::answer(ask, list) && hud::listStart(list.data) == 0xC00);
    static const uint8_t c01[] = {0x00, 0x32, 0x00, 0x20, 0x3C, 0x01, 0xC0, 0xA0};
    CHECK(hud::listStart(std::vector<uint8_t>(c01, c01 + 8)) == 0xC01);
    CHECK(hud::listStart(std::vector<uint8_t>()) == 0 && hud::listStart(std::vector<uint8_t>(c01, c01 + 5)) == 0);
}

// the owner's car: the list, the fields at once, and area 15 beside them; written to flash once in its life
void ownerF15() {
    Lines log; Car car(ownF15()); Kept kept;
    hud::App a(hud::Options(), car, log);
    a.recognise(kNone, false, &kept);
    car.drive(a, 20000);
    CHECK(car.sent.empty() && a.code() == hud::kCodeListening);        // the HUD rpm off: not even a question
    a.setDraw(true);
    car.drive(a, 1000);
    CHECK(a.state() == hud::App::kDrawing && a.cluster().type == hud::k6waFull && car.sent[0].fkt == hud::kFunctionList);
    CHECK(car.sentAt[car.firstCommand()] - car.sentAt[0] <= 120 && car.firstCommand() <= 2);
    CHECK(car.sent[0].dst == 0x0101 && car.sent[0].op == hud::kOpGet && car.sent[0].tx == 0 && car.sent[0].data.empty());
    car.drive(a, 20000);
    CHECK(kept.writes == 1 && !kept.resets && hud::clusterLine(kept.c) == "6wa-full area15\n");
    CHECK(car.text(0x10) == "810" && car.text(0x0D) == "rpm" && a.code() == hud::kCodeDrawing);
    CHECK(a.clusterShown() == hud::k6waFull && a.asked() == hud::kAskedKnown && a.hudSeen() == hud::kHudNotSaid);
    CHECK(car.count(hud::kImageGetSize) == 1 && car.count(hud::kStateWord) == 3);     // never answered: asked three times, no more
    CHECK(a.status(car.now).find(" cluster=1 asked=2 hud=0 ") != std::string::npos);
    for (size_t i = 0; i < car.sent.size(); ++i) CHECK(car.sent[i].inst == 0 && car.sent[i].tx == 0);
    // the next start: nothing is written again, area 15 is not asked for again
    Lines log2; Car next(ownF15()); hud::App b(on(), next, log2);
    b.recognise(kept.c, true, &kept);
    next.drive(b, 30000);
    CHECK(kept.writes == 1 && b.state() == hud::App::kDrawing && next.count(hud::kImageGetSize) == 0);
    // the network goes and comes back: asked again, drawn at once meanwhile
    next.world.linkUp = false; next.drive(b, 5000);
    next.kombi.silentUntil = next.now + 60000; next.world.linkUp = true;
    const size_t before = next.sent.size(); next.drive(b, 200);
    CHECK(b.state() == hud::App::kDrawing && next.sent[before].fkt == hud::kFunctionList && next.count(0x210, before) > 0);
}

// a word that says "off" when asked for must not empty the owner's HUD: nobody has read a 6WA-full's answer yet
void ownerStateWord() {
    for (int kind = 0; kind < 3; ++kind) {
        Lines log; Kombi k = ownF15(); k.state = kind == 0 ? 0x1C79 : kind == 1 ? 0xFFFF : 0x5C79;
        Car car(k); hud::App a(on(), car, log);
        a.recognise(kNone, false, 0);
        car.drive(a, 15000);
        CHECK(a.state() == hud::App::kDrawing && a.hudSeen() == (kind == 0 ? hud::kHudOff : kind == 1 ? hud::kHudNotSaid : hud::kHudOn));
        for (size_t i = 0; i < car.sent.size(); ++i) CHECK(car.sent[i].tx == 0);      // FFFF: it works on type 0, so it stays there
        // told by itself after it was seen on: then off is off
        a.take(car.state(0x1C79), car.now); car.drive(a, 500);
        CHECK((a.code() == hud::kCodeHudOff) == (kind == 2) && a.hudSeen() == hud::kHudOff);
        a.take(car.state(0x5C79), car.now); car.drive(a, 500);
        CHECK(a.state() == hud::App::kDrawing);
    }
}

// no answer to a question of anybody's may leave the owner's HUD dark: heard once or by two receivers, at the first start or
// after the ignition was off, ours or nbt_cluster's. Only what the cluster tells by itself after an "on" does, as in 0.7.3
void askedWordNeverStops() {
    const hud::Cluster own(hud::k6waFull, false, true);
    for (int kind = 0; kind < 8; ++kind) {
        Lines log; Kombi k = ownF15(); k.state = kind & 4 ? 0x5C79 : 0x1C79;
        Car car(k); car.twice = kind & 1; hud::App a(on('D'), car, log);
        a.recognise(kind & 2 ? own : kNone, (kind & 2) != 0, 0);
        car.drive(a, 30000);
        CHECK(a.state() == hud::App::kDrawing && a.hudSeen() == (kind & 4 ? hud::kHudOn : hud::kHudOff));
        for (int way = 0; way < 3; ++way) {         // the ignition off, the link gone, iDrive restarted: "off" is the first answer after it
            car.kombi.state = 0x5C79; a.take(car.state(0x5C79), car.now); car.drive(a, 500);
            if (way == 0) car.rpm = 0; else if (way == 1) car.world.linkUp = false; else car.world.hmiDown = true;
            car.drive(a, 60000);
            car.kombi.state = 0x1C79; car.rpm = 810; car.world.linkUp = true; car.world.hmiDown = false;
            car.drive(a, 3000); car.kombi.state = 0x5C79; car.drive(a, 120000);
            CHECK(a.state() == hud::App::kDrawing && a.code() == hud::kCodeDrawing);
        }
        // told by itself after an "on": off, and on again
        a.take(car.state(0x5C79), car.now); car.drive(a, 500);
        car.kombi.state = -1; a.take(car.state(0x1C79), car.now); car.drive(a, 500);
        CHECK(a.code() == hud::kCodeHudOff);
        a.take(car.state(0x5C79), car.now); car.drive(a, 500);
        CHECK(a.state() == hud::App::kDrawing);
        // off although it is not: once a minute it is asked, and an "on" ends it
        a.take(car.state(0x1C79), car.now); car.drive(a, 500);
        CHECK(a.code() == hud::kCodeHudOff);
        car.kombi.state = 0x5C79; car.drive(a, 62000);
        CHECK(a.state() == hud::App::kDrawing);
    }
    {   // nbt_cluster asked, before anything said "on"
        Lines log; Car car(ownF15()); hud::App a(on(), car, log); a.recognise(own, true, 0);
        car.drive(a, 60000);
        a.take(car.state(0x1C79), car.now); car.drive(a, 120000);
        CHECK(a.state() == hud::App::kDrawing && a.hudSeen() == hud::kHudOff);
    }
}

// switched off in iDrive, then the ignition off and on, then switched on without a word from the cluster: found by asking
void offOverAnIgnition() {
    const Kombi all[] = {ownF15(), extended(true), wb(true)};
    for (int kind = 0; kind < 3; ++kind) {
        const uint8_t inst = kind == 2 ? 2 : 0;
        Lines log; Car car(all[kind]); hud::App a(on(), car, log); a.recognise(kNone, false, 0);
        car.drive(a, 20000);
        a.take(car.state(0x5C78, inst), car.now); car.drive(a, 2000);      // past the second in which an "off" may be our own answer
        CHECK(a.state() == hud::App::kDrawing);
        car.kombi.state = 0x1C78; a.take(car.state(0x1C78, inst), car.now); car.drive(a, 1000);
        CHECK(a.code() == hud::kCodeHudOff);
        car.rpm = 0; car.drive(a, 60000);
        const size_t quiet = car.commands();
        car.rpm = 810; car.drive(a, 20000);
        CHECK(a.recogniser().known() && a.code() == hud::kCodeHudOff && car.commands() == quiet);
        car.kombi.state = 0x5C78; car.drive(a, 62000);
        CHECK(a.state() == hud::App::kDrawing);
    }
}

// the state word's question names no area: an answer that does must not be compared with one
void stateWordRefused() {
    static const uint8_t ops[] = {hud::kOpErrorAck, hud::kOpResultAck, hud::kOpError};
    for (int kind = 0; kind < 3; ++kind) {
        Lines log; Car car(ownF15()); hud::App a(on(), car, log);
        a.recognise(hud::Cluster(hud::k6waFull, false, true), true, 0);     // area 15 is proven: the word is asked for first
        for (int i = 0; i < 500 && !car.count(hud::kStateWord); ++i) car.drive(a, 20);
        CHECK(car.count(hud::kStateWord) == 1 && !car.count(hud::kImageGetSize));
        hud::In m = car.state(0x0017); m.op = ops[kind]; m.data.push_back(0x05);
        a.take(m, car.now); car.drive(a, 20000);
        CHECK(a.state() == hud::App::kDrawing && !a.cluster().slow);
        // with error 41 each time it is asked on type 0: not over and over
        Lines log2; Car late(ownF15()); hud::App b(on(), late, log2); b.recognise(hud::Cluster(hud::k6waFull, false, true), true, 0);
        unsigned answered = 0;
        for (int i = 0; i < 1000; ++i) {
            late.drive(b, 20);
            if (late.count(hud::kStateWord) == answered) continue;
            answered = late.count(hud::kStateWord);
            m.data.clear();
            if (ops[kind] != hud::kOpError) { m.data.push_back(0x00); m.data.push_back(0x00); }
            m.data.push_back(0x41);
            b.take(m, late.now);
        }
        CHECK(b.state() == hud::App::kDrawing && answered >= 1 && answered <= 4);
    }
}

// A 6WB known from the last start is drawn 1.5 s after the first question, maybe before its last answer, which says that 20 is as
// large as 1F (a car's log of 2027-01-02): nothing stands in them yet, so nothing is hidden and shown anew for that
void drawnBeforeKnown() {
    unsigned before = 0;
    for (int ms = 260; ms <= 420; ms += 20) {
        Lines log; Kombi k = wb(true); k.ms0 = ms; Car car(k); car.slowBus = true;
        hud::App a(on('B'), car, log); a.recognise(hud::Cluster(hud::k6wb), true, 0);
        car.world.gear = 3;
        for (int i = 0; i < 400 && a.state() != hud::App::kDrawing; ++i) car.drive(a, 20);
        before += !a.recogniser().known();
        car.drive(a, 10000);
        CHECK(a.recogniser().known() && a.gearDrawn() && !log.has("HUD fields hidden") && !log.has("refused"));
    }
    CHECK(before);
    // hidden before the first bar went out, the fields still waiting on the bus: that bar asks for a confirmation too
    Lines log; Car car(wb(true)); car.slowBus = true; hud::App a(on(), car, log); a.recognise(hud::Cluster(hud::k6wb), true, 0);
    for (int i = 0; i < 400 && a.state() != hud::App::kDrawing; ++i) car.drive(a, 20);
    CHECK(!car.count(0x227));
    a.setDraw(false); car.drive(a, 5000);
    CHECK(car.count(0x227) == 1 && !car.shown(0x17) && !log.has("without confirmation"));
    for (size_t i = 0; i < car.sent.size(); ++i) CHECK(car.sent[i].op != hud::kOpStart);
}

// a list that is empty, cut or unknown is no answer: asked again; the stored type is used meanwhile, and stays when it never clears
void oddLists() {
    for (int kind = 0; kind < 6; ++kind) {
        Lines log; Car car(ownF15()); Kept kept; car.badLists = kind < 3 ? 1 + kind : -1; car.twice = kind & 1;
        const bool stored = kind != 2 && kind != 5;
        hud::App a(on(), car, log); a.recognise(stored ? hud::Cluster(hud::k6waFull) : kNone, false, &kept);
        car.drive(a, 2000);
        if (stored) CHECK(a.state() == hud::App::kDrawing);
        car.drive(a, 60000);
        CHECK((a.state() == hud::App::kDrawing) == (kind != 5) && a.recogniser().known() == (kind < 3));
        if (kind >= 3) CHECK(car.count(hud::kFunctionList) == 3 && a.recogniser().gaveUp());
        if (kind == 5) CHECK(a.code() == hud::kCodeNoCluster && car.commands() == 0);
    }
}

// FFFF for a state word alone moves no cluster that is known to take type 0; error 41 does
void noStateWordAlone() {
    Kept kept; kept.c = hud::Cluster(hud::k6waFull, false, true);
    for (int start = 0; start < 4; ++start) {
        Lines log; Kombi k = ownF15(); k.state = 0xFFFF; k.ms0 = 220; Car car(k); car.slowBus = true; car.twice = start & 1;
        hud::App a(on(), car, log); a.recognise(kept.c, true, &kept);
        car.drive(a, 60000);
        CHECK(!a.cluster().slow && a.state() == hud::App::kDrawing);
        for (size_t i = 0; i < car.sent.size(); ++i) CHECK(car.sent[i].tx == 0);
    }
    CHECK(kept.writes == 0 && kept.resets == 0);
    Lines log; Kombi k = ownF15(); k.noType0 = true; Car car(k); hud::App a(on(), car, log); a.recognise(kept.c, true, &kept);
    car.drive(a, 30000);
    CHECK(a.cluster().slow && a.state() == hud::App::kDrawing);
}

// BMW's navigation begins to draw: BMW's bar is back on every cluster, and nothing of ours stands beside its arrow
void handsOver() {
    const Kombi all[] = {ownF15(), extended(true), china(), wb(true)};
    for (int n = 0; n < 4; ++n) for (const char* d = "BCD"; *d; ++d) for (int odd = 0; odd < 2; ++odd) {
        Lines log; Car car(all[n]); hud::App a(on(*d), car, log); a.recognise(kNone, false, 0);
        car.world.gear = 8; car.drive(a, 40000);
        if (odd) { car.world.gear = 7; car.drive(a, 1500); }           // the other one of a 6WB's two areas
        const hud::Layout& l = hud::layoutOf(a.cluster().type);
        CHECK(car.shown(l.bar) == (*d == 'B'));
        const bool second = n == 3 && car.shown(0x20);
        const size_t before = car.sent.size();
        for (int i = 0; i < 6; ++i) a.take(car.foreign(0x21D, l.drawA, l.inst), car.now);
        car.drive(a, 3000);
        CHECK(a.code() == hud::kCodeOthers && car.shown(l.bar));
        for (size_t i = before; i < car.sent.size(); ++i) CHECK(car.sent[i].data[1] == l.bar || (second && car.sent[i].data[1] == 0x20));
        if (n == 3) CHECK(!car.shown(0x20) && (!second || car.last(0x220, 0x20) > &car.sent[before - 1]));
        car.drive(a, 22000);
        CHECK(a.state() == hud::App::kDrawing);
    }
}

// area 15 refused at this start: drawn all the same, asked again 10 s apart, five times at most
void area15Later() {
    for (unsigned refusals = 1; refusals < 8; refusals += 3) {
        Lines log; Kombi k = ownF15(); k.refusals15 = refusals; Car car(k); Kept kept; hud::App a(on(), car, log);
        a.recognise(kNone, false, &kept);
        car.drive(a, 90000);
        CHECK(a.state() == hud::App::kDrawing && a.cluster().type == hud::k6waFull && kept.writes == 1);
        CHECK(car.asked15 == (refusals < 5 ? refusals + 1 : 5u) && kept.c.wide == (refusals < 5));
    }
}

void lateAndSilent() {
    {   // the cluster still sleeps: asked again with growing pauses, at both addresses; then drawn at once
        Lines log; Kombi k = ownF15(); k.silentUntil = 20000; Car car(k); hud::App a(on(), car, log);
        a.recognise(kNone, false, 0);
        car.drive(a, 19900);
        CHECK(car.commands() == 0 && a.code() == hud::kCodeAsking && a.asked() == hud::kAskedNow && car.questions() <= 10);
        bool both = false;
        for (size_t i = 1; i < car.sent.size(); ++i) both = both || car.sent[i].dst == 0x0102;
        CHECK(both);
        car.drive(a, 20000);
        CHECK(a.state() == hud::App::kDrawing);
    }
    {   // no cluster answers and none was known: nothing is drawn, and the asking ends
        Lines log; Kombi k = ownF15(); k.silentUntil = 1000000000; Car car(k); hud::App a(on('D'), car, log);
        a.recognise(kNone, false, 0);
        car.drive(a, 180000);
        CHECK(car.commands() == 0 && a.code() == hud::kCodeNoCluster && a.asked() == hud::kAskedNoAnswer && a.clusterShown() == 0);
        const unsigned asked = car.questions();
        CHECK(asked == 16);
        car.drive(a, 300000);
        CHECK(car.questions() == asked);
        // the engine was off for a while: the ignition came on again, so it is asked once more
        car.rpm = 0; car.drive(a, 60000);
        CHECK(car.questions() == asked);
        car.kombi.silentUntil = 0; car.rpm = 800; car.drive(a, 2000);
        CHECK(a.state() == hud::App::kDrawing);
    }
    {   // given up, then switched off and on by hand: one more try
        Lines log; Kombi k = ownF15(); k.silentUntil = 200000; Car car(k); hud::App a(on(), car, log);
        a.recognise(kNone, false, 0);
        car.drive(a, 210000);
        CHECK(a.code() == hud::kCodeNoCluster);
        a.setDraw(false); car.drive(a, 1000); a.setDraw(true); car.drive(a, 1000);
        CHECK(a.state() == hud::App::kDrawing);
    }
    for (int kind = 0; kind < 2; ++kind) {   // silent, but the type is known from the last start, or this install has drawn: as today
        Lines log; Kombi k = ownF15(); k.silentUntil = 1000000000; Car car(k); hud::App a(on(), car, log);
        a.recognise(kind ? hud::Cluster(hud::k6waFull) : kNone, !kind, 0);
        car.drive(a, 1400);
        CHECK(car.commands() == 0);
        car.drive(a, 200000);
        CHECK(a.state() == hud::App::kDrawing && a.code() == hud::kCodeNoAnswer && car.text(0x10) == "810" && car.sent.back().tx == 0);
        CHECK(a.clusterShown() == hud::k6waFull && a.asked() == hud::kAskedNoAnswer);      // Diagnostics must not say that nothing is drawn
    }
}

void elsewhere() {
    for (int kind = 0; kind < 2; ++kind) {   // at 0102; 0101 is silent, or another instrument that has no such block
        Lines log; Kombi k = ownF15(); k.address = 0x0102; k.otherAnswers = kind; Car car(k); hud::App a(on(), car, log);
        a.recognise(kNone, false, 0);
        car.drive(a, 3000);
        CHECK(a.state() == hud::App::kDrawing && a.code() == hud::kCodeDrawing && log.has("answers from 0102"));
        for (size_t i = car.firstCommand(); i < car.sent.size(); ++i) CHECK(car.sent[i].dst == 0x0102);
    }
}

// error 41, or FFFF for a state word: everything on type 4, texts in UTF-16, less often
void type4Only() {
    for (int kind = 0; kind < 3; ++kind) {
        Lines log; Kombi k = ownF15(); k.noType0 = true; k.state = kind ? 0xFFFF : -1;
        Car car(k); Kept kept; hud::App a(on(kind == 2 ? 'C' : 0), car, log); car.world.gear = 7;
        a.recognise(kNone, false, &kept);
        car.drive(a, 60000);
        CHECK(a.state() == hud::App::kDrawing && a.code() == hud::kCodeDrawing && a.cluster().slow && kept.c.slow && kept.resets == 1);
        CHECK(log.has("error 41") && car.text(0x10) == "810" && !a.terminal().refused() && a.confirm() == hud::kConfirmNeeded);
        size_t from = 0;
        for (size_t i = 0; i < car.sent.size(); ++i) if (!car.isQuestion(i) && car.sent[i].tx == 0) from = i + 1;
        CHECK(from < car.sent.size() && car.sentAt[from] < 8000);
        for (size_t i = from; i < car.sent.size(); ++i) {
            const hud::Out& m = car.sent[i];
            if (m.fblock != hud::kTerminal || m.fkt == hud::kStateWord || m.fkt == hud::kFunctionList) continue;
            CHECK(m.tx == 4 && m.op == hud::kOpStartResultAck && (m.fkt != 0x210 || m.data[2] == 0));
        }
        car.rpm = 1000; const size_t before = car.sent.size();
        for (int i = 0; i < 50; ++i) { car.rpm += 20; car.drive(a, 200); }
        CHECK(car.count(0x210, before) >= 8 && car.count(0x210, before) <= 12);
        // the next start: type 0 is asked first all the same, and nothing is proven or written anew
        const unsigned writes = kept.writes;
        Car next(k); Lines log2; hud::App b(on(), next, log2);
        b.recognise(kept.c, true, &kept);
        next.drive(b, 40000);
        CHECK(b.state() == hud::App::kDrawing && b.cluster().slow && kept.writes == writes && writes <= 2 && next.sent[0].tx == 0);
        for (size_t i = next.firstCommand(); i < next.sent.size(); ++i) CHECK(next.sent[i].tx == 4 || next.isQuestion(i));
        bool first0 = false;
        for (size_t i = 0; i < next.sent.size(); ++i) if (next.sent[i].fkt == hud::kImageGetSize) { first0 = next.sent[i].tx == 0; break; }
        CHECK(first0);
    }
    {   // nothing at all on type 0, and FFFF for a state word
        Lines log; Kombi k = extended(true); k.noType0 = true; k.state = 0xFFFF; k.ms0 = 70; Car car(k);
        hud::App a(on(), car, log); a.recognise(kNone, false, 0);
        car.drive(a, 30000);
        CHECK(a.cluster().type == hud::k6waExtended && a.cluster().slow);
    }
}

void kinds() {
    struct { Kombi k; hud::ClusterType type; } const all[] = {
        {ownF15(), hud::k6waFull}, {extended(true), hud::k6waExtended}, {extended(false), hud::k6waExtendedNoHud},
        {wb(true), hud::k6wb}, {wb(false), hud::k6wbNoHud}};
    for (size_t i = 0; i < sizeof all / sizeof *all; ++i) {
        Lines log; Car car(all[i].k); Kept kept; hud::App a(on(), car, log);
        a.recognise(kNone, false, &kept);
        car.drive(a, 40000);
        CHECK(a.cluster().type == all[i].type && kept.c.type == all[i].type && kept.writes == 1 && a.asked() == hud::kAskedKnown);
        CHECK(kept.resets == (all[i].type == hud::k6waFull ? 0u : 1u));
        if (hud::hasHud(all[i].type)) continue;
        CHECK(car.commands() == 0 && a.code() == hud::kCodeNoHud && a.hudSeen() == hud::kHudNone);
        const unsigned asked = car.questions();
        car.drive(a, 120000);
        CHECK(car.questions() == asked && asked <= 8);
    }
    {   // a retrofitted 6WB whose 82/02 answers with the cluster's own size: no HUD
        Kombi k = wb(true); k.w17hud = k.w17; k.h17hud = k.h17;
        Lines log; Car car(k); hud::App a(on(), car, log); a.recognise(kNone, false, 0);
        car.drive(a, 20000);
        CHECK(a.cluster().type == hud::k6wbNoHud && car.commands() == 0 && a.code() == hud::kCodeNoHud);
    }
    {   // a 6WB that refuses area 17 with an ErrorAck at first
        Kombi k = wb(true); k.refusals17 = 2;
        Lines log; Car car(k); hud::App a(on(), car, log); a.recognise(kNone, false, 0);
        car.drive(a, 20000);
        CHECK(a.cluster().type == hud::k6wb);
    }
    {   // the HUD's terminal silent at this start: what the last one found holds
        Kombi k = wb(false);
        Lines log; Car car(k); Kept kept; hud::App a(on(), car, log); a.recognise(hud::Cluster(hud::k6wb), false, &kept);
        car.drive(a, 40000);
        CHECK(a.cluster().type == hud::k6wb && kept.writes == 0);
    }
    {   // a list nobody has described
        Kombi k = extended(true); k.start = 0xC02;
        Lines log; Car car(k); hud::App a(on(), car, log); a.recognise(kNone, true, 0);
        car.drive(a, 20000);
        CHECK(car.commands() == 0 && a.code() == hud::kCodeNoCluster && car.count(hud::kFunctionList) == 3 && log.has("unknown") && log.has("cluster's function list from 0101: 00"));
    }
    {   // another type than at the last start: never drawn with the old one's fields, its proofs go
        Lines log; Car car(ownF15()); Kept kept; hud::App a(on(), car, log); a.recognise(hud::Cluster(hud::k6wb), true, &kept);
        car.drive(a, 20000);
        CHECK(a.state() == hud::App::kDrawing && kept.resets == 1 && kept.c.type == hud::k6waFull);
        for (size_t i = 0; i < car.sent.size(); ++i) CHECK(car.sent[i].inst == 0);
    }
    {   // the new type cannot be written: nothing is drawn, as its proof would pass for the old one's. Switched on again: one more try
        Lines log; Car car(ownF15()); Kept kept; kept.works = false; hud::App a(on(), car, log);
        a.recognise(hud::Cluster(hud::k6wb), true, &kept);
        car.drive(a, 20000);
        CHECK(car.commands() == 0 && a.code() == hud::kCodeNotSaved && log.count("could not be written") == 1);
        kept.works = true; a.setDraw(false); car.drive(a, 500); a.setDraw(true); car.drive(a, 1000);
        CHECK(a.state() == hud::App::kDrawing && kept.writes >= 1);
    }
    {   // the owner's car whose flash takes nothing: drawn all the same, tried once
        Lines log; Car car(ownF15()); Kept kept; kept.works = false; hud::App a(on(), car, log);
        a.recognise(kNone, false, &kept); car.drive(a, 60000);
        CHECK(a.state() == hud::App::kDrawing && log.count("could not be written") == 1);
    }
}

void chinaF15() {
    Lines log; Car car(china()); Kept kept; hud::App a(on(), car, log);
    a.recognise(kNone, false, &kept);
    car.drive(a, 40000);
    CHECK(a.cluster().type == hud::k6waFullOther && log.has("extended's fields from here on"));
    CHECK(kept.c.type == hud::k6waFullOther && kept.resets == 1);
    car.kombi.state = 0x5C7C; a.take(car.state(0x5C7C), car.now); car.drive(a, 1000);
    CHECK(a.code() == hud::kCodeInCluster && a.hudSeen() == hud::kHudInCluster);
    {   // the owner's car on a bad day: the same refusals, but area 15 was proven before, or is now: its own fields stay
        for (int kind = 0; kind < 2; ++kind) {
            Kombi k = china(); k.wide = true; k.refusals15 = kind ? 0 : 99;
            Lines l; Car c(k); Kept f; hud::App b(on(), c, l);
            b.recognise(hud::Cluster(hud::k6waFull, false, !kind), true, &f);
            c.drive(b, 60000);
            CHECK(b.cluster().type == hud::k6waFull && !l.has("extended's fields"));
            for (size_t i = 0; i < c.sent.size(); ++i) CHECK(c.isQuestion(i) || (c.sent[i].data[1] != 0x03 && c.sent[i].data[1] != 0x02));
        }
    }
}

// every layout on every cluster with a HUD: inside its drawing area, only in its own fields, whole shapes
struct Kind { Kombi k; hud::ClusterType type; int x0, x1, y0, y1; };
std::vector<Kind> huds() {
    const Kind all[] = {{ownF15(), hud::k6waFull, 24, 144, 0, 113}, {extended(true), hud::k6waExtended, 0, 150, 6, 93},
                        {china(), hud::k6waFullOther, 0, 150, 6, 93}, {wb(true), hud::k6wb, 0, 175, 1, 115}, {wb(true), hud::k6wb, 0, 139, 1, 89}};
    std::vector<Kind> v(all, all + 5);
    v[4].k.planeW = 140; v[4].k.planeH = 90; v[4].k.otherW = 0; v[4].k.otherH = 0;       // a smaller area, and 20 not like it
    return v;
}
double areaOf(const hud::Shape& s) {
    double sum = 0;
    for (size_t i = 0; i < s.size(); ++i) { const hud::Point &a = s[i], &b = s[(i + 1) % s.size()]; sum += double(a.x) * b.y - double(b.x) * a.y; }
    return sum < 0 ? -sum / 2 : sum / 2;
}
void limits() {
    static const char gears[] = {0, 'P', 'R', 'N', '1', '2', '3', '4', '5', '6', '7', '8'};
    static const int modes[] = {0, 3, 4, 5, 6, 7, 8, 9};
    const std::vector<Kind> all = huds();
    for (size_t n = 0; n < all.size(); ++n) {
        unsigned out = 0, flat = 0, high = 0;
        const Kind& k = all[n];
        const hud::Fit texts = hud::fitFor(k.type, k.k.planeW, k.k.planeH, true), none = hud::fitFor(k.type, k.k.planeW, k.k.planeH, false);
        for (size_t g = 0; g < sizeof gears; ++g) for (int what = 0; what < 2; ++what) {
            for (int lit = 0; lit <= (what ? int(hud::kDialSegments) : 0); ++lit) {
                const std::vector<hud::Shape> s = what ? hud::dialShapes(lit, gears[g]) : hud::gearShapes(gears[g]);
                for (size_t i = 0; i < s.size(); ++i) {
                    const hud::Shape f = hud::fitted(s[i], texts);
                    flat += f.size() < 3 || areaOf(f) < 1 || f.size() > size_t(hud::kShapePoints);
                    for (size_t p = 0; p < f.size(); ++p) {
                        // the dial goes 4 further on the 6WA-full: seen whole on the owner's F15
                        out += f[p].x < k.x0 || f[p].x > k.x1 + (what && !n ? 4 : 0) || f[p].y < k.y0 || f[p].y > k.y1;
                        high += k.type == hud::k6wb && f[p].y < k.k.planeH * 28 / 100;     // under the texts
                    }
                }
            }
        }
        for (int maxRpm = 6000; maxRpm <= 8000; maxRpm += 1000) for (int lit = 0; lit <= hud::kSportSteps; ++lit)
            for (size_t g = 0; g < sizeof gears; ++g) for (size_t m = 0; m < sizeof modes / sizeof *modes; ++m) {
                const std::vector<hud::ColouredShape> s = hud::sportShapes(lit, maxRpm, gears[g], modes[m], k.type != hud::k6waFull);
                for (size_t i = 0; i < s.size(); ++i) {
                    const hud::Shape f = hud::fitted(s[i].shape, none);
                    flat += f.size() < 3 || areaOf(f) < 1;
                    if (k.type != hud::k6waFull) CHECK(s[i].colour == 4);
                    for (size_t p = 0; p < f.size(); ++p) out += f[p].x < k.x0 || f[p].x > k.x1 || f[p].y < k.y0 || f[p].y > k.y1;
                }
            }
        CHECK(!out && !flat && !high && texts.percent >= hud::kFitLeast);
        if (out || flat || high) printf("  kind %u: %u points outside, %u shapes without an area, %u over the texts\n", unsigned(n), out, flat, high);
    }
}

void drawsOnAll() {
    const std::vector<Kind> all = huds();
    for (size_t n = 1; n < all.size(); ++n) for (int design = 0; design < 5; ++design) {
        const hud::Layout& l = hud::layoutOf(all[n].type);
        Lines log; Car car(all[n].k); hud::App a(on("\0ABCD"[design]), car, log);
        a.recognise(kNone, false, 0);
        car.world.gear = 8; car.world.driveMode = 3;
        car.drive(a, 40000);
        CHECK(a.state() == hud::App::kDrawing && a.code() == hud::kCodeDrawing && a.cluster().type == all[n].type);
        CHECK(a.terminal().foreign() == 0 && a.hudSeen() == (n == 2 ? hud::kHudNotSaid : hud::kHudOn));
        CHECK(car.text(l.dist) == (design == 4 ? "" : "810") && car.text(l.unit) == (design == 4 ? "" : "rpm") && car.shown(l.area) && car.shown(l.dist));
        CHECK(car.text(l.street) == (design == 1 ? "D4 COMFORT" : design == 2 || design == 3 ? "COMFORT" : ""));
        CHECK(car.shown(l.bar) == (design < 3) && car.last(0x229, l.bar) && car.last(0x229, l.bar)->data.size() == 18);
        CHECK((design == 2 && a.gearDrawn()) || (design == 3 && a.dialDrawn()) || (design == 4 && a.sportDrawn()) || (design < 2 && !car.count(0x21D)));
        CHECK(a.confirm() == hud::kConfirmNeeded);
        const bool guided = all[n].type != hud::k6wb;
        size_t from = car.sent.size();
        for (size_t i = car.sent.size(); i-- > 0;) if (guided ? car.sent[i].fblock == hud::kNavStd : !car.isQuestion(i)) from = i;
        unsigned guidances = 0, out = 0;
        for (size_t i = 0; i < car.sent.size(); ++i) {
            const hud::Out& m = car.sent[i];
            if (m.fblock == hud::kNavStd) { ++guidances; CHECK(m.fkt == 0x276 && m.data[0] == 1 && m.op == hud::kOpStatus && m.inst == 0); continue; }
            if (car.isQuestion(i) || i < from) continue;                // the China car first refuses the 6WA-full's fields
            CHECK(m.inst == l.inst && m.op == hud::kOpStartResultAck && m.tx == 0);
            if (m.fkt == 0x210) CHECK(m.data[2] == 1);                  // Latin-1 only
            if (m.fkt != 0x21D) continue;
            for (size_t p = 6; p + 3 < m.data.size(); p += 4) {
                const int x = int16_t(m.data[p] << 8 | m.data[p + 1]), y = int16_t(m.data[p + 2] << 8 | m.data[p + 3]);
                out += x < all[n].x0 || x > all[n].x1 || y < all[n].y0 || y > all[n].y1;
            }
        }
        CHECK(!out && (guided ? guidances >= 1 : guidances == 0));
        // BMW's navigation draws on our terminal: away at once, its fields left alone but for the bar we had hidden; 20 s later again
        size_t quiet = car.sent.size();
        const int moved = all[n].type == hud::k6wb && car.shown(0x20);      // what stands in 20 goes, 1F is BMW's now
        for (int i = 0; i < 4; ++i) a.take(car.foreign(i == 3 ? 0x20E : 0x21D, l.drawA, l.inst), car.now);
        car.drive(a, 15000);
        CHECK(a.code() == hud::kCodeOthers && car.sent.size() == quiet + (design > 2) + 2 * moved);
        car.drive(a, 8000);
        CHECK(a.state() == hud::App::kDrawing);
        // the phone's route, and nobody draws: hidden after 3 s, the guidance given back
        car.world.navActive = true; quiet = car.sent.size(); car.drive(a, 2500);
        for (size_t i = quiet; i < car.sent.size(); ++i) CHECK(car.sent[i].fkt != 0x21D);
        car.drive(a, 2000);
        CHECK(a.code() == hud::kCodePhone && !car.shown(l.area) && !car.shown(l.dist) && !car.shown(l.bar) && car.text(l.dist).empty());
        if (all[n].type == hud::k6wb) CHECK(!car.shown(0x1F) && !car.shown(0x20) && !car.shown(0x18) && !car.shown(0x19));
        car.world.navActive = false; car.drive(a, 8000);
        CHECK(a.state() == hud::App::kDrawing && car.shown(l.area));
        a.setDraw(false); car.drive(a, 1000); quiet = car.sent.size(); car.drive(a, 20000);
        CHECK(car.sent.size() == quiet && !car.shown(l.area));           // off: not a single message
    }
}

// a 6WB's HUD shows every shape as it comes: none may go into an area that is seen, and something is seen all the time
void hiddenWhileDrawn() {
    for (int pair = 0; pair < 2; ++pair) {
        Lines log; Kombi k = wb(true); if (!pair) { k.otherW = 100; }
        Car car(k); hud::App a(on('D'), car, log); a.recognise(kNone, false, 0);
        car.world.gear = 7; car.world.driveMode = 4;
        for (int i = 0; i < 60; ++i) { car.rpm = 1000 + i % 20 * 200; car.drive(a, 500); }
        bool seen[2] = {false, false}; unsigned wrong = 0, drawings = 0, dark = 0;
        for (size_t i = 0; i < car.sent.size(); ++i) {
            const hud::Out& m = car.sent[i];
            if (car.isQuestion(i) || m.data.size() < 2 || (m.data[1] != 0x1F && m.data[1] != 0x20)) continue;
            const int at = m.data[1] - 0x1F;
            if (m.fkt == 0x204) { if (m.data[2] && !seen[at]) ++drawings; seen[at] = m.data[2]; if (pair && drawings > 1 && !seen[0] && !seen[1]) ++dark; }
            if (m.fkt == 0x21D || m.fkt == 0x220) wrong += seen[at];
            if (!pair && m.fkt == 0x21D) CHECK(at == 0);
        }
        CHECK(!wrong && drawings > 10 && !dark && car.count(0x20E) == 0);
    }
    // on a real bus, with a route of the phone's at any moment of a redraw: nothing of ours is seen beside its first arrow, and the
    // queue (128) never fills
    for (int kind = 0; kind < 3; ++kind) {
        unsigned most = 0, left = 0;
        for (int start = 0; start < 60; ++start) {
            Lines log; Car car(kind == 0 ? wb(true) : kind == 1 ? extended(true) : ownF15()); car.slowBus = true;
            hud::Options o = on('D'); o.maxRpm = 8000; hud::App a(o, car, log);
            a.recognise(hud::Cluster(kind == 0 ? hud::k6wb : kind == 1 ? hud::k6waExtended : hud::k6waFull), true, 0);
            car.world.gear = 12; car.world.driveMode = 9; car.world.leverOn = true; car.world.letter = 'S';
            for (int i = 0; i < 24; ++i) { car.rpm = 1000 + i % 20 * 300; car.drive(a, 400); }
            car.drive(a, start * 20);
            CHECK(a.sportDrawn());
            car.world.navActive = true; car.drive(a, 1500);
            const hud::Layout& l = hud::layoutOf(a.cluster().type);
            bool seen[2] = {false, false}; unsigned ours[2] = {0, 0};
            for (size_t i = 0; i < car.sent.size(); ++i) {
                const hud::Out& m = car.sent[i];
                if (m.data.size() < 2 || (m.data[1] != l.drawA && m.data[1] != l.drawB)) continue;
                const int at = m.data[1] == l.drawB;
                if (m.fkt == 0x204) seen[at] = m.data[2] != 0;
                if (m.fkt == 0x20E) { seen[at] = false; seen[!at] = true; }
                if (m.fkt == 0x220) ours[at] = 0;
                if (m.fkt == 0x21D) ++ours[at];
            }
            // a whole Sport may stand until the route's first arrow empties its area; half of one may not
            left += (ours[0] && !seen[0]) || (seen[0] && seen[1]) || (ours[0] && ours[1]);
            a.setGear('B'); car.world.navActive = false; car.drive(a, 9000); a.setGear('D'); car.drive(a, 3000);
            CHECK(a.sportDrawn());
            a.setDraw(false); car.drive(a, 3000);
            CHECK(!car.shown(l.area));
            if (car.most > most) most = car.most;
        }
        printf("kind %d on a real bus: at most %u waiting\n", kind, most);
        CHECK(most < 110 && !left);
    }
    {   // what BMW draws in the cluster, 82/00, beside its HUD is no reason to leave the HUD
        Lines log; Car car(wb(true)); hud::App a(on(), car, log); a.recognise(kNone, false, 0);
        car.drive(a, 10000);
        for (int i = 0; i < 8; ++i) a.take(car.foreign(0x21D, 0x1F, 0), car.now);
        car.drive(a, 1000);
        CHECK(a.state() == hud::App::kDrawing);
        // the guiding step 2, never 1, before the frame is shown
        const hud::Out* const step = car.last(0xC07, 0x17);
        CHECK(step && step->data.size() == 5 && step->data[4] == 2 && step->inst == 2 && step < car.last(0x204, 0x17));
    }
    {   // an area too small for shapes: the texts all the same
        Lines log; Kombi k = wb(true); k.planeH = 40; Car car(k); hud::App a(on('C'), car, log); a.recognise(kNone, false, 0);
        car.world.gear = 7; car.drive(a, 20000);
        CHECK(a.state() == hud::App::kDrawing && !car.count(0x21D) && car.shown(0x35) && car.text(0x1B) == "810");
    }
}

hud::In navSize(const Car& car, int w, int h) {
    hud::In m; m.src = car.kombi.address; m.dst = 0x2027; m.fblock = hud::kNavStd; m.inst = 0; m.fkt = hud::kNavSize; m.op = hud::kOpSetGet;
    m.data.push_back(1); hud::put16(m.data, unsigned(h)); hud::put16(m.data, unsigned(w)); m.data.push_back(0);
    return m;
}
// a 6WA-extended's guidance moves between the HUD and the cluster
void guidanceMoves() {
    {   // told by the word (an F82): hidden in the cluster, shown anew in the HUD
        Lines log; Car car(extended(true)); hud::App a(on('B'), car, log); a.recognise(kNone, false, 0); car.world.gear = 7;
        car.drive(a, 10000);
        CHECK(a.state() == hud::App::kDrawing);
        car.kombi.state = 0x5C7C; a.take(car.state(0x5C7C), car.now); car.drive(a, 1000);
        CHECK(a.code() == hud::kCodeInCluster && a.hudSeen() == hud::kHudInCluster && !car.shown(0x01));
        const size_t quiet = car.commands(); car.drive(a, 20000);
        CHECK(car.commands() == quiet);
        car.kombi.state = 0x5C78; a.take(car.state(0x5C78), car.now); car.drive(a, 3000);
        CHECK(a.state() == hud::App::kDrawing && a.gearDrawn() && car.shown(0x01));
        // 0x0004 means nothing beside 0x0001
        a.take(car.state(0x5C7D), car.now); car.kombi.state = 0x5C7D; car.drive(a, 20000);
        CHECK(a.state() == hud::App::kDrawing);
        car.kombi.state = 0x1C78; a.take(car.state(0x1C78), car.now); car.drive(a, 1000);
        CHECK(a.code() == hud::kCodeHudOff);
        // switched on again, and the cluster does not tell: found by asking once a minute
        car.kombi.state = 0x5C78; car.drive(a, 62000);
        CHECK(a.state() == hud::App::kDrawing);
    }
    {   // told by the size alone (an F33), whose word stays the old one
        Lines log; Car car(extended(true)); hud::App a(on(), car, log); a.recognise(kNone, false, 0);
        car.drive(a, 10000);
        const unsigned words = car.count(hud::kStateWord);
        a.take(navSize(car, 226, 160), car.now); car.drive(a, 2000);
        CHECK(a.code() == hud::kCodeInCluster && car.count(hud::kStateWord) > words);
        car.drive(a, 10000);
        a.take(navSize(car, 184, 94), car.now); car.drive(a, 3000);
        CHECK(a.state() == hud::App::kDrawing);
        // the same size again is no move
        const size_t shows = car.count(0x229); a.take(navSize(car, 184, 94), car.now); car.drive(a, 20000);
        CHECK(car.count(0x229) == shows);
    }
    {   // no state word and no size: where the fields would show is not known, so nothing is drawn
        Lines log; Kombi k = extended(true); k.state = -1; Car car(k); hud::App a(on(), car, log); a.recognise(kNone, false, 0);
        car.drive(a, 600000);
        CHECK(car.commands() == 0 && a.code() == hud::kCodeAsking && car.questions() < 25);
        a.take(navSize(car, 184, 94), car.now); car.drive(a, 1000);
        CHECK(a.state() == hud::App::kDrawing);
    }
    {   // "guidance active" itself sends the guidance to the cluster, and its end back: not to and fro all the time
        Lines log; Car car(extended(true)); hud::App a(on(), car, log); a.recognise(kNone, false, 0);
        size_t at = 0; unsigned shows = 0;
        for (int i = 0; i < 6000; ++i) {
            car.drive(a, 100);
            for (; at < car.sent.size(); ++at) if (car.sent[at].fblock == hud::kNavStd) {
                car.kombi.state = car.sent[at].data[0] ? 0x5C7C : 0x5C78; shows += car.sent[at].data[0];
                a.take(car.state(unsigned(car.kombi.state)), car.now);
            }
        }
        CHECK(shows >= 5 && shows <= 16);
    }
}

// the file and the guards in a folder of their own
void onFlash() {
    char dir[] = "/tmp/nbthud-cluster-XXXXXX";
    CHECK(mkdtemp(dir) != 0);
    const std::string d(dir), file = d + "/cluster", tmp = file + ".tmp";
    const std::string n[] = {d + "/draw", d + "/draw-attempt", d + "/draw-attempt.tmp", d + "/draw-proven", d + "/draw-proven.tmp"};
    const hud::DrawPaths p = {dir, n[0].c_str(), n[1].c_str(), n[2].c_str(), n[3].c_str(), n[4].c_str()};
    hud::DrawGuard guard(p);
    hud::DrawGuard* const guards[] = {&guard};
    hud::ClusterFile store(dir, file.c_str(), tmp.c_str(), guards, 1);
    CHECK(hud::ClusterFile::load(file.c_str()).type == hud::kClusterUnknown);
    CHECK(page_guard::mark(dir, n[3].c_str(), n[4].c_str()) && guard.start() == hud::DrawGuard::kProven);
    CHECK(store.save(hud::Cluster(hud::k6waFull, false, true), false) && guard.proven());
    CHECK(hud::ClusterFile::load(file.c_str()).wide);
    CHECK(store.save(hud::Cluster(hud::k6wb), true) && !guard.proven() && !guard.armed() && access(n[3].c_str(), F_OK) != 0);
    CHECK(hud::ClusterFile::load(file.c_str()).type == hud::k6wb);
    {   // updated from a version that did not ask: a silent cluster is drawn on as before, the mark goes with the first answer, and
        // what was drawn blindly on another type is not trusted there
        const std::string before = d + "/drawn-before";
        for (int kind = 0; kind < 2; ++kind) {
            CHECK(page_guard::mark(dir, before.c_str(), tmp.c_str())); unlink(file.c_str());
            hud::DrawGuard fresh(p); hud::DrawGuard* const all[] = {&fresh};
            CHECK(fresh.start() == hud::DrawGuard::kFresh && !fresh.proven());
            hud::ClusterFile updated(dir, file.c_str(), tmp.c_str(), all, 1, before.c_str());
            Lines log; Kombi k = kind ? wb(false) : ownF15(); k.silentUntil = 60000; Car car(k); hud::App a(on(), car, log); a.setGuard(&fresh);
            a.recognise(hud::ClusterFile::load(file.c_str()), access(before.c_str(), F_OK) == 0, &updated);
            car.drive(a, 50000);
            CHECK(a.state() == hud::App::kDrawing && fresh.armed() && access(before.c_str(), F_OK) == 0);     // guarded as any new build
            car.drive(a, 70000);
            CHECK(access(before.c_str(), F_OK) != 0 && (a.state() == hud::App::kDrawing) == !kind);
            CHECK(hud::ClusterFile::load(file.c_str()).type == (kind ? hud::k6wbNoHud : hud::k6waFull));
            unlink(n[1].c_str());
        }
        CHECK(store.save(hud::Cluster(hud::k6wb), true));
    }
    // it proves itself again on the new one
    CHECK(guard.open() && access(n[1].c_str(), F_OK) == 0);
    bool proved = false;
    for (long long t = 0; t <= 121000; t += 1000) proved = guard.tick(true, t) || proved;
    CHECK(proved && access(n[3].c_str(), F_OK) == 0);
    hud::ClusterFile nowhere("/tmp/nbthud-none", "/tmp/nbthud-none/cluster", "/tmp/nbthud-none/cluster.tmp", guards, 0);
    CHECK(!nowhere.save(hud::Cluster(hud::k6wb), true));
    for (size_t i = 0; i < 5; ++i) unlink(n[i].c_str());
    unlink(file.c_str()); rmdir(dir);
}

}

int main() {
    f15AsBefore();
    storedLines();
    ownerF15();
    ownerStateWord();
    askedWordNeverStops();
    offOverAnIgnition();
    stateWordRefused();
    drawnBeforeKnown();
    oddLists();
    noStateWordAlone();
    handsOver();
    area15Later();
    lateAndSilent();
    elsewhere();
    type4Only();
    kinds();
    chinaF15();
    limits();
    drawsOnAll();
    hiddenWhileDrawn();
    guidanceMoves();
    onFlash();
    printf("%d cluster checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
