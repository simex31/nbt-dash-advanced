// SPDX-License-Identifier: GPL-3.0-only
// PC tests of D, S and M in the HUD (apps/nbt-hud/lever.hpp): what the gearbox's answers mean, when it may be asked and when
// not, the lock it shares with NBT Dash, and the letter in every layout. Run by tools/run_tests.sh.
#include "apps/nbt-hud/lever.hpp"
#include "apps/nbt-hud/lever_main.hpp"
#include "tests/hud_cars.hpp"
#include <deque>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace cars;

namespace {

int g_checks = 0, g_failed = 0;
#define CHECK(c) do { ++g_checks; if (!(c)) { ++g_failed; printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

// the tunnel and a gearbox behind it
struct Box : dash::Link {
    long long now;
    int lever, program;
    int leverBytes, programBytes;      // how long its answers are
    unsigned nrc, huNrc;               // refuses, or the head unit does
    bool silent, silentProgram, neverReady, hangs, broken; const char* lost;
    int ms;
    std::vector<dash::Bytes> asked; std::vector<long long> askedAt;
    std::deque<std::pair<long long, dash::Bytes> > due;
    unsigned overlaps, starts;
    bool inFlight;
    Box() : now(0), lever(3), program(1), leverBytes(6), programBytes(2), nrc(0), huNrc(0), silent(false), silentProgram(false), neverReady(false),
            hangs(false), broken(false), lost(0), ms(60), overlaps(0), starts(0), inFlight(false) {}
    bool start() { ++starts; return !broken; }
    bool ready() { return starts && !neverReady; }
    bool registered() { return starts != 0; }
    int sent() { return hangs ? 0 : 1; }
    const char* failure() { return lost; }
    void counters(char* line, unsigned) { line[0] = 0; }
    bool take(dash::Bytes& f) {
        if (due.empty() || due.front().first > now) return false;
        f = due.front().second; due.pop_front(); inFlight = false;
        return true;
    }
    bool send(const dash::Bytes& f) {
        asked.push_back(f); askedAt.push_back(now);
        if (inFlight && !silent) ++overlaps;
        const bool prog = f[10] == 0x44;
        if (silent || (silentProgram && prog)) return true;
        inFlight = true;
        dash::Bytes a;
        if (huNrc) { const uint8_t r[] = {0xF0, 0x63, 0x7F, 0x31, uint8_t(huNrc)}; a.assign(r, r + 5); }
        else {
            dash::Bytes u;
            if (nrc) { u.push_back(0x7F); u.push_back(0x22); u.push_back(uint8_t(nrc)); }
            else {
                u.push_back(0x62); u.push_back(f[10]); u.push_back(f[11]);
                if (prog) for (int i = 0; i < programBytes; ++i) u.push_back(uint8_t(i == 1 ? program : 0));
                else for (int i = 0; i < leverBytes; ++i) u.push_back(uint8_t(i == 1 ? 4 : i == 3 ? lever : 0));
            }
            const uint8_t h[] = {0xF0, 0x63, 0x71, 0x01, 0x0F, 0x0B, 0x18, uint8_t(u.size() >> 8), uint8_t(u.size())};
            a.assign(h, h + 9); a.insert(a.end(), u.begin(), u.end());
        }
        due.push_back(std::make_pair(now + ms, a));
        return true;
    }
};
struct Lock : hud::TunnelLock {
    const Box& box; bool held, busy; unsigned takes; long long since, longest, total;
    explicit Lock(const Box& b) : box(b), held(false), busy(false), takes(0), since(0), longest(0), total(0) {}
    bool take() { if (busy) return false; CHECK(!held); held = true; ++takes; since = box.now; return true; }
    void release() { held = false; const long long t = box.now - since; total += t; if (t > longest) longest = t; }
};
// the process, which becomes a new one each time it leaves the tunnel
struct Run {
    Lines log; Box box; Lock lock; hud::LeverReader* p; bool wanted, others, on; unsigned lives;
    Run() : lock(box), p(new hud::LeverReader(box, lock, log)), wanted(true), others(false), on(true), lives(1) {}
    ~Run() { delete p; }
    void go(long long ms) {
        for (const long long end = box.now + ms; box.now < end; box.now += 10) {
            p->step(box.now, wanted, others, on);
            if (!p->leave()) continue;
            CHECK(!p->connected() && !lock.held);
            const hud::LeverCarry c = p->carry();
            delete p; p = new hud::LeverReader(box, lock, log, c); ++lives; box.due.clear(); box.inFlight = false;
        }
    }
    char letter() const { return hud::leverLetter(p->value(), box.now); }
private:
    Run(const Run&); Run& operator=(const Run&);
};

void meanings() {
    for (int lever = -1; lever < 12; ++lever) for (int program = -1; program < 12; ++program) {
        hud::Lever v; v.lever = lever; v.program = program; v.leverMs = v.programMs = 1000;
        const bool gate = lever >= 4 && lever <= 6;
        const char want = lever == 0 || lever == 3 ? 'D' : lever == 7 ? 'M' : gate && (program == 2 || program == 3) ? 'S' :
                          gate && (program == 0 || program == 8) ? 'M' : 0;
        CHECK(hud::leverLetter(v, 2000) == want);
        CHECK(!hud::leverLetter(v, 1000 + 7000) && !hud::leverLetter(v, 500));       // old, or from the future
        const hud::Lever r = hud::parseLever(hud::leverLine(v).c_str());
        CHECK(r.lever == lever && r.program == program && r.leverMs == 1000 && r.programMs == 1000);
    }
    CHECK(hud::parseLever("").lever == -1 && hud::parseLever("L1 3 1000 1 10").lever == -1 && hud::parseLever("L2 3 1 1 1\n").lever == -1);
    // the sample of an F36: 00 04 00 06 00 00 is 6
    const uint8_t f36[] = {0x62, 0xDA, 0x27, 0x00, 0x04, 0x00, 0x06, 0x00, 0x00}, prog[] = {0x62, 0x44, 0x23, 0x00, 0x08};
    CHECK(hud::leverValue(hud::kLeverDid, dash::Bytes(f36, f36 + 9)) == 6 && hud::leverValue(hud::kProgramDid, dash::Bytes(prog, prog + 5)) == 8);
    CHECK(hud::leverValue(hud::kLeverDid, dash::Bytes(f36, f36 + 8)) == -2 && hud::leverValue(hud::kProgramDid, dash::Bytes(prog, prog + 4)) == -2);
    CHECK(hud::leverValue(hud::kProgramDid, dash::Bytes(f36, f36 + 9)) == -1 && hud::leverValue(hud::kLeverDid, dash::Bytes()) == -1);
    CHECK(hud::leverAsked("1000\n", 3000) && !hud::leverAsked("1000\n", 4000) && !hud::leverAsked("", 10) && !hud::leverAsked("5000\n", 10));
    CHECK(hud::dashWants("W1 1000 3 0\n", 2500) && !hud::dashWants("W1 1000 3 0\n", 3500) && !hud::dashWants("", 10));
}

void traffic() {
    {   // nothing before it is wanted, not even the link; then one request at a time, slowly, the lock held for each alone
        Run r; r.wanted = false; r.go(60000);
        CHECK(r.box.starts == 0 && r.lock.takes == 0);
        r.wanted = true; r.go(60000);
        CHECK(r.letter() == 'D' && r.box.asked.size() >= 35 && r.box.asked.size() <= 41 && !r.box.overlaps && !r.lock.held);
        CHECK(r.lock.longest <= 80 && r.lock.total < 60000 * 6 / 100 && r.lock.takes == r.box.asked.size());
        static const uint8_t lever[] = {0x63, 0xF0, 0x31, 0x01, 0x0F, 0x0B, 0x18, 0x00, 0x03, 0x22, 0xDA, 0x27};
        for (size_t i = 0; i < r.box.asked.size(); ++i) CHECK(r.box.asked[i] == dash::Bytes(lever, lever + 12));     // D needs the lever only
        CHECK(r.log.count("gearbox DA27: 00 04 00 03 00 00") == 1);    // as it came, once
        // into the gate: the program follows within half a second, then both in turn
        r.box.lever = 5; r.box.program = 2; r.go(2200);
        CHECK(r.letter() == 'S');
        r.box.program = 8; r.go(3500);
        CHECK(r.letter() == 'M');
        r.box.lever = 3; r.go(3500);
        CHECK(r.letter() == 'D' && !r.box.overlaps);
        // not wanted any more: no request, and the letter goes
        r.wanted = false; const size_t n = r.box.asked.size(); r.go(20000);
        CHECK(r.box.asked.size() == n && !r.letter() && !r.lock.held);
        r.wanted = true; r.go(2000);
        CHECK(r.letter() == 'D');
    }
    {   // NBT Dash's page wants the tunnel: nothing is asked, and a request under way lets go of the lock at once
        Run r; r.go(5000);
        r.box.ms = 1500;
        while (!r.lock.held) r.go(10);
        const unsigned starts = r.box.starts;
        r.others = true; r.go(20);
        CHECK(!r.lock.held && !r.p->connected() && r.lives == 2);       // and off the tunnel
        const size_t n = r.box.asked.size(); r.go(60000);
        CHECK(r.box.asked.size() == n && !r.p->over() && r.box.starts == starts);
        r.others = false; r.box.ms = 60; r.go(4900);
        CHECK(r.box.starts == starts);                                  // 5 s after they are done
        r.go(2000);
        CHECK(r.letter() == 'D' && r.box.starts == starts + 1);
        r.on = false; r.go(20);                                         // the HUD rpm off: not one request, off the tunnel too
        CHECK(!r.p->connected()); const size_t m = r.box.asked.size(); r.go(30000);
        CHECK(r.box.asked.size() == m && r.box.starts == starts + 1);
        r.on = true; r.go(3000); CHECK(r.letter() == 'D');
    }
    {   // another app on the tunnel from the beginning: not even a link
        Run r; r.others = true; r.go(60000);
        CHECK(r.box.starts == 0 && r.lives == 1);
    }
    {   // the MOST link changes: a new one after 30 s, later after longer, the fifth time no more
        Run r; r.go(5000); CHECK(r.letter() == 'D');
        static const int pauses[] = {30000, 60000, 120000, 300000};
        for (int i = 0; i < 4; ++i) {
            const unsigned starts = r.box.starts;
            r.box.lost = "link-state"; r.go(20); r.box.lost = 0;
            CHECK(!r.p->over()); r.go(pauses[i] - 100);
            CHECK(r.box.starts == starts);
            r.go(3000); CHECK(r.box.starts == starts + 1 && r.letter() == 'D');
        }
        r.box.lost = "link-state"; r.go(20); r.box.lost = 0; r.go(900000);
        CHECK(r.p->over() && r.box.starts == 5);
    }
    {   // the service writes and takes back its word
        char dir[] = "/tmp/nbthud-ask-XXXXXX"; CHECK(mkdtemp(dir) != 0);
        const std::string f = std::string(dir) + "/ask", tmp = f + ".tmp"; char text[32];
        hud::LeverAsk ask(f.c_str(), tmp.c_str());
        ask.step(false, 100); CHECK(access(f.c_str(), F_OK) != 0);
        ask.step(true, 1000); ask.step(true, 1500); hud::smallFile(f.c_str(), text, sizeof text); CHECK(atoi(text) == 1000);
        ask.step(true, 2000); hud::smallFile(f.c_str(), text, sizeof text); CHECK(atoi(text) == 2000);
        ask.step(false, 2020); CHECK(access(f.c_str(), F_OK) != 0);
        ask.step(true, 2040); CHECK(access(f.c_str(), F_OK) == 0); ask.step(false, 2060); rmdir(dir); CHECK(access(dir, F_OK) != 0);
    }
    {   // another reader holds the lock: asked for it every 10 s, said once
        Run r; r.lock.busy = true; r.go(60000);
        CHECK(r.box.asked.empty() && r.log.count("another app reads") == 1 && !r.p->over());
        r.lock.busy = false; r.go(11000);
        CHECK(r.letter() == 'D');
    }
    for (int kind = 0; kind < 4; ++kind) {   // refused by the gearbox or the head unit, or answers of another length: given up after three
        Run r;
        if (kind == 0) r.box.nrc = 0x31;
        if (kind == 1) r.box.huNrc = 0x31;
        if (kind == 2) r.box.leverBytes = 5;
        if (kind == 3) r.box.leverBytes = 7;
        r.go(600000);
        CHECK(r.box.asked.size() == 3 && r.p->over() && !r.lock.held && !r.letter() && r.log.has("not asked for any more"));
    }
    {   // the program alone refused: D and M of the lever stay
        Run r; r.box.lever = 6; r.box.programBytes = 1; r.go(60000);
        CHECK(!r.p->over() && !r.letter() && r.log.has("the shift program is not asked for"));
        unsigned programs = 0;
        for (size_t i = 0; i < r.box.asked.size(); ++i) programs += r.box.asked[i][10] == 0x44;
        CHECK(programs == 3);
        r.box.lever = 7; r.go(3000); CHECK(r.letter() == 'M');
        r.box.lever = 0; r.go(3000); CHECK(r.letter() == 'D');
        r.box.lever = 1; r.go(3000); CHECK(!r.letter());
    }
    {   // the program alone never answered: six tries, then the lever only
        Run r; r.box.lever = 5; r.box.silentProgram = true; r.go(120000);
        unsigned programs = 0;
        for (size_t i = 0; i < r.box.asked.size(); ++i) programs += r.box.asked[i][10] == 0x44;
        CHECK(programs == 6 && !r.p->over() && !r.lock.held && r.log.count("the shift program is not asked for") == 1);
        r.box.lever = 3; r.go(3000); CHECK(r.letter() == 'D');
        r.box.lever = 5; r.others = true; r.go(1000); r.others = false; r.go(20000);      // nor by the process it becomes
        programs = 0;
        for (size_t i = 0; i < r.box.asked.size(); ++i) programs += r.box.asked[i][10] == 0x44;
        CHECK(programs == 6 && r.lives == 2);
    }
    for (int kind = 0; kind < 3; ++kind) {   // no answer, or busy: less and less often, then no more
        Run r; r.box.silent = kind == 0; r.box.huNrc = kind == 1 ? 0x25 : kind == 2 ? 0x21 : 0;
        r.go(600000);
        CHECK(r.box.asked.size() == 6 && r.p->over() && !r.lock.held && r.lock.longest <= 2020);
        for (size_t i = 1; i < r.box.askedAt.size(); ++i) CHECK(r.box.askedAt[i] - r.box.askedAt[i - 1] >= (i < 2 ? 5000 : i < 3 ? 15000 : 60000));
    }
    {   // pending: waited for 5 s at most
        Run r; r.box.huNrc = 0x78; r.go(6000);
        CHECK(r.lock.longest >= 4900 && r.lock.longest <= 5020);
    }
    {   // a send that never returns, a link that never comes, one that cannot start
        Run r; r.box.hangs = true; r.box.silent = true; r.go(20000);
        CHECK(r.p->over() && r.box.asked.size() == 1 && !r.lock.held);
        Run s; s.box.neverReady = true; s.go(900000); CHECK(s.p->over() && s.box.asked.empty() && s.box.starts == 5);
        Run u; u.box.broken = true; u.go(900000); CHECK(u.p->over() && u.box.starts == 5);
    }
    {   // a late answer to the lever is not the program's
        Run r; r.box.lever = 5; r.go(3000);
        r.box.ms = 2500; r.go(30000);
        CHECK(!r.letter() && r.p->value().program != 4 && !r.box.due.size());
    }
}

// with the real lock file: NBT Dash's reader gets it between two requests
void sharedLock() {
    char path[] = "/tmp/nbthud-lock-XXXXXX";
    const int fd = mkstemp(path); CHECK(fd >= 0); close(fd);
    dash::ReaderLock mine;
    CHECK(mine.take(path));
    CHECK(dash::lockHeldBy(getpid(), path) == false);
    mine.release();
    dash::ReaderLock again; CHECK(again.take(path));
    again.release();
    // NBT Dash's reader comes while another process holds it: the gearbox reader in a request (it is waited for), or any other
    const std::string link = std::string(path) + "-link";
    for (int lever = 0; lever < 2; ++lever) {
        int ready[2]; char c = 0;
        CHECK(pipe(ready) == 0);
        const pid_t child = fork();
        if (!child) {
            dash::ReaderLock on, shared;
            const bool ok = (!lever || on.take(link.c_str())) && shared.take(path) && write(ready[1], "1", 1) == 1;
            usleep(300000);
            _exit(!ok);
        }
        CHECK(child > 0 && read(ready[0], &c, 1) == 1);
        dash::ReaderLock dash;
        CHECK(dash::takeFromLever(dash, path, link.c_str()) == (lever == 1));
        dash.release();
        int status = 1;
        CHECK(waitpid(child, &status, 0) == child && !status);
        close(ready[0]); close(ready[1]);
    }
    unlink(link.c_str());
    unlink(path);
}

double areaOf(const hud::Shape& s) {
    double sum = 0;
    for (size_t i = 0; i < s.size(); ++i) { const hud::Point &a = s[i], &b = s[(i + 1) % s.size()]; sum += double(a.x) * b.y - double(b.x) * a.y; }
    return sum < 0 ? -sum / 2 : sum / 2;
}
void letters() {
    // the letters in every layout on every HUD stay where the layouts may be (test_hud_cluster.cpp limits())
    struct { hud::ClusterType type; int x0, x1, y0, y1; } const all[] = {
        {hud::k6waFull, 24, 144, 0, 113}, {hud::k6waExtended, 0, 150, 6, 93}, {hud::k6wb, 0, 175, 1, 115}};
    for (size_t n = 0; n < 3; ++n) for (const char* l = "DSM"; *l; ++l) for (char g = '1'; g <= '8'; ++g) for (int design = 0; design < 3; ++design) {
        std::vector<hud::Shape> s, without;
        if (design == 0) { s = hud::largeShapes(g, *l); without = hud::gearShapes(g); }
        if (design == 1) { s = hud::dialShapes(12, g, *l); without = hud::dialShapes(12, g); }
        for (int i = 0; design == 2 && i < 2; ++i) {
            const std::vector<hud::ColouredShape> c = hud::sportShapes(20, 8000, g, 9, n != 0, i ? 0 : *l);
            for (size_t k = 0; k < c.size(); ++k) (i ? without : s).push_back(c[k].shape);
        }
        CHECK(s.size() > without.size());
        const hud::Fit f = hud::fitFor(all[n].type, 176, 116, design != 2);
        for (size_t i = 0; i < s.size(); ++i) {
            const hud::Shape q = hud::fitted(s[i], f);
            CHECK(q.size() >= 3 && areaOf(q) >= 1);
            for (size_t p = 0; p < q.size(); ++p)
                CHECK(q[p].x >= all[n].x0 && q[p].x <= all[n].x1 + (design == 1 && !n ? 4 : 0) && q[p].y >= all[n].y0 && q[p].y <= all[n].y1);
        }
    }
    CHECK(hud::largeShapes('4', 0).size() == hud::gearShapes('4').size() && hud::largeShapes('4', 0)[0][0].x == hud::gearShapes('4')[0][0].x);
    // the app: off as before; on, the letter with a forward gear only, drawn anew when it changes
    for (int design = 0; design < 4; ++design) {
        Lines log; Car car(ownF15()); hud::Options o; o.draw = true; o.gear = "ABCD"[design];
        hud::App a(o, car, log); a.recognise(hud::Cluster(hud::k6waFull, false, true), true, 0);
        car.world.gear = 8; car.world.letter = 'S';                     // not ticked: whatever the file says
        car.drive(a, 6000);
        CHECK(a.state() == hud::App::kDrawing && !log.has("lever") && a.wantsLever());
        if (!design) CHECK(car.text(0x0C) == "D4");
        size_t before = car.count(0x21D);
        car.world.letter = 0; car.world.leverOn = true; car.drive(a, 3000);
        if (!design) CHECK(car.text(0x0C) == "4");                      // ticked and not known: no D that nobody said
        else CHECK(car.count(0x21D) == before);
        static const char order[] = {'D', 'S', 'M', 0};
        for (int i = 0; i < 4; ++i) {
            before = car.count(0x21D);
            car.world.letter = order[i]; car.drive(a, 3000);
            if (!design) { char want[3] = {order[i], '4', 0}; CHECK(car.text(0x0C) == (order[i] ? want : want + 1)); }
            else CHECK(car.count(0x21D) > before);
        }
        car.world.letter = 'S'; car.drive(a, 3000);
        for (int gear = 1; gear <= 3; ++gear) {                         // N, R, P: as without it
            car.world.gear = gear; car.drive(a, 3000);
            CHECK(!a.wantsLever());
            if (!design) CHECK(car.text(0x0C) == (gear == 1 ? "N" : gear == 2 ? "R" : "P"));
        }
        car.world.gear = 8; car.rpm = 0; car.drive(a, 3000);            // the engine is off
        CHECK(!a.wantsLever());
        car.rpm = 900; car.drive(a, 3000); CHECK(a.wantsLever());
        car.world.navActive = true; car.drive(a, 500); CHECK(!a.wantsLever());
    }
    {   // no gear layout chosen: nothing to ask for
        Lines log; Car car(ownF15()); hud::Options o; o.draw = true; hud::App a(o, car, log);
        car.world.gear = 8; car.world.leverOn = true; car.drive(a, 5000);
        CHECK(a.state() == hud::App::kDrawing && !a.wantsLever());
    }
}

}

int main() {
    meanings();
    traffic();
    sharedLock();
    letters();
    printf("%d lever checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
