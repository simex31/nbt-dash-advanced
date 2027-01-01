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
        // told by itself, or seen on before: then off is off
        a.take(car.state(0x1C79), car.now); car.drive(a, 500);
        CHECK(a.code() == hud::kCodeHudOff && a.hudSeen() == hud::kHudOff);
        a.take(car.state(0x5C79), car.now); car.drive(a, 500);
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
        CHECK(car.commands() == 0 && a.code() == hud::kCodeNoCluster && log.has("unknown end") && log.has("cluster's function list from 0101: 00"));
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
    area15Later();
    lateAndSilent();
    elsewhere();
    type4Only();
    kinds();
    chinaF15();
    onFlash();
    printf("%d cluster checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
