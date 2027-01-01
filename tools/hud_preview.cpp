// SPDX-License-Identifier: GPL-3.0-only
// What nbt-hud draws, as text for tools/hud_preview.py: every filled shape of each layout on each kind of cluster, from the
// commands the service itself sends to a pretend car (tests/hud_cars.hpp).
#include "tests/hud_cars.hpp"
#include <stdlib.h>

namespace {
// what stands in the HUD at the end: the shapes of the area that is seen
void show(const cars::Car& car, const hud::App& app, const char* title) {
    const hud::Layout& l = hud::layoutOf(app.cluster().type);
    std::vector<std::string> area[2];
    bool seen[2] = {false, false};
    std::string colour[2] = {"4", "4"};
    for (size_t i = 0; i < car.sent.size(); ++i) {
        const hud::Out& m = car.sent[i];
        if (m.fblock != hud::kTerminal || m.data.size() < 2 || m.data[0]) continue;
        const int at = m.data[1] == l.drawA ? 0 : m.data[1] == l.drawB ? 1 : -1;
        if (at < 0) continue;
        char b[32];
        if (m.fkt == 0x220) area[at].clear();
        if (m.fkt == 0x204) seen[at] = m.data[2] != 0;
        if (m.fkt == 0x20E) { seen[at] = false; seen[1 - at] = true; }
        if (m.fkt == 0x21B) { snprintf(b, sizeof b, "%u", m.data[2]); colour[at] = b; }
        if (m.fkt != 0x21D) continue;
        std::string s = "shape " + colour[at];
        for (size_t p = 6; p + 3 < m.data.size(); p += 4) {
            snprintf(b, sizeof b, " %d,%d", int16_t(m.data[p] << 8 | m.data[p + 1]), int16_t(m.data[p + 2] << 8 | m.data[p + 3]));
            s += b;
        }
        area[at].push_back(s);
    }
    printf("picture %s\n", title);
    printf("top %s\n", car.shown(l.street) ? car.text(l.street).c_str() : "");
    printf("rpm %s %s\n", car.text(l.dist).c_str(), car.text(l.unit).c_str());
    if (car.shown(l.bar)) printf("bar %d\n", car.last(0x227, l.bar) ? car.last(0x227, l.bar)->data[5] : 0);
    for (int a = 0; a < 2; ++a) if (seen[a]) for (size_t i = 0; i < area[a].size(); ++i) puts(area[a][i].c_str());
}
}

// usage: hud_preview [KIND LAYOUT RPM MAXRPM GEAR MODE]...    KIND f, e or w; LAYOUT A to D, with D, S or M after it for the
// lever ("BS"); GEAR driving.gear's number
int main(int argc, char** argv) {
    for (int i = 1; i + 5 < argc; i += 6) {
        cars::Lines log;
        cars::Car car(argv[i][0] == 'e' ? cars::extended(true) : argv[i][0] == 'w' ? cars::wb(true) : cars::ownF15());
        hud::Options o; o.draw = true; o.gear = argv[i + 1][0]; o.maxRpm = atoi(argv[i + 3]);
        hud::App app(o, car, log);
        app.recognise(hud::Cluster(), false, 0);
        car.rpm = atoi(argv[i + 2]); car.world.gear = atoi(argv[i + 4]); car.world.driveMode = atoi(argv[i + 5]);
        car.world.leverOn = argv[i + 1][1] != 0; car.world.letter = argv[i + 1][1];
        car.drive(app, 20000);
        char title[80];
        snprintf(title, sizeof title, "%s %s", argv[i][0] == 'e' ? "6WA-extended" : argv[i][0] == 'w' ? "6WB" : "6WA-full",
                 argv[i + 1][0] == 'A' ? "Text" : argv[i + 1][0] == 'B' ? "Large" : argv[i + 1][0] == 'C' ? "Dial" : "Sport");
        show(car, app, title);
    }
    return 0;
}
