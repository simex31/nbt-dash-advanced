// SPDX-License-Identifier: GPL-3.0-only
// Runs the real reader logic against a pretend car on a PC, in simulated time, the way the head-unit program will:
// first it asks the engine and gearbox units who they are (22 F150), picks their value files from
// profiles/index.cfg (or car.cfg), then reads the dashboard values and one fault scan. It leaves the same files the
// page would read on the head unit, and prints every frame that would go through the tunnel.
//
// usage: sim_reader <car> <profiles dir> <out dir> [seconds] [car.cfg]
//        cars: f15-30d f10-520d f30-328i f15-50i unknown
#include "core/records.hpp"
#include "sim/drive.hpp"
#include <stdlib.h>

using namespace dash;

static bool save(const std::string& path, const std::string& text) {
    FILE* f = fopen(path.c_str(), "w");
    if (!f) return false;
    const bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    return fclose(f) == 0 && ok;
}

static bool plainName(const std::string& name) {
    if (name.empty() || name.size() > 60 || name[0] == '.') return false;
    for (size_t i = 0; i < name.size(); ++i) {
        const char c = name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_')) return false;
    }
    return true;
}

int main(int argc, char** argv) {
    if (argc < 4) { fprintf(stderr, "usage: sim_reader <car> <profiles dir> <out dir> [seconds] [car.cfg]\n"); return 2; }
    FakeCar car;
    if (!sampleCar(argv[1], car)) { fprintf(stderr, "unknown car %s\n", argv[1]); return 2; }
    const std::string dir = argv[2], out = argv[3];
    const long long seconds = argc > 4 ? atoi(argv[4]) : 12;
    std::string forced_engine, forced_gearbox;
    loadCarConfig(argc > 5 ? argv[5] : "", forced_engine, forced_gearbox);
    Catalog catalog;
    if (!catalog.load((dir + "/index.cfg").c_str())) { fprintf(stderr, "index.cfg does not parse\n"); return 2; }

    // 1. who are you?
    printf("-- identify\n");
    const Profile who = identityProfile();
    Reader asker(who);
    asker.want(3, 0);
    Drive idDrive(asker, car);
    idDrive.trace = true;
    Identity engine, gearbox;
    while (idDrive.now_ms < 8000 + kPendingMs && asker.ok()) {   // two silent units take over 9 s
        idDrive.step();
        engine = identify(asker, 0, kEngine, catalog);
        gearbox = identify(asker, 1, kGearbox, catalog);
        if (settled(engine) && settled(gearbox) && !asker.waiting()) break;
    }
    if (!asker.ok()) { printf("identify ended: %s\n", asker.error()); return 1; }
    const std::string engine_file = choose(forced_engine, engine, "engine-generic.cfg");
    const std::string gearbox_file = choose(forced_gearbox, gearbox, "gearbox-generic.cfg");
    if (!plainName(engine_file) || !plainName(gearbox_file)) { fprintf(stderr, "bad profile name in car.cfg\n"); return 2; }
    printf("engine  %s -> %s\ngearbox %s -> %s\n", engine.entry ? engine.entry->sgbd.c_str() : "unknown",
           engine_file.c_str(), gearbox.entry ? gearbox.entry->sgbd.c_str() : "unknown", gearbox_file.c_str());

    // 2. the dashboard and one fault scan
    Profile profile;
    if (!profile.load((dir + "/" + engine_file).c_str()) || !profile.append((dir + "/" + gearbox_file).c_str())) {
        fprintf(stderr, "profile does not parse: %s + %s\n", engine_file.c_str(), gearbox_file.c_str());
        return 2;
    }
    printf("-- read\n");
    Reader reader(profile);
    if (engine.state == Identity::kSilent) reader.markSilent(kEngine);
    else if (asker.answered(kEngine)) reader.markAnswered(kEngine);
    if (gearbox.state == Identity::kSilent) reader.markSilent(kGearbox);
    else if (asker.answered(kGearbox)) reader.markAnswered(kGearbox);
    Drive drive(reader, car, idDrive.now_ms + 250);
    drive.trace = true;
    const long long start = drive.now_ms;
    while (drive.now_ms < start + seconds * 1000 && reader.ok()) {
        reader.want((1u << profile.value_count) - 1, drive.now_ms >= start + 1500 ? 1 : 0);
        drive.step();
    }
    if (!reader.ok()) printf("session ended: %s\n", reader.error());
    const bool ok = save(out + "/values", formatValues(reader, profile.value_count)) &&
                    save(out + "/faults", formatFaults(reader, profile)) &&
                    save(out + "/car", formatIdentity(kEngine, engine, engine_file) +
                                       formatIdentity(kGearbox, gearbox, gearbox_file));
    printf("requests=%u forbidden=%u overlap=%d files=%s\n", car.requests, car.forbidden,
           int(drive.overlap || idDrive.overlap), ok ? "written" : "FAILED");
    return ok && reader.ok() && !car.forbidden && !drive.overlap && !idDrive.overlap ? 0 : 1;
}
