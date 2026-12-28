// SPDX-License-Identifier: GPL-3.0-only
// Runs a Reader against a pretend car in simulated time: what the head-unit program's loop and the MOST tunnel do.
#ifndef NBT_DASH_SIM_DRIVE_HPP
#define NBT_DASH_SIM_DRIVE_HPP

#include "core/reader.hpp"
#include "sim/fake_car.hpp"
#include <deque>

namespace dash {

struct Drive {
    Reader& reader;
    FakeCar& car;
    long long now_ms, delay_ms;          // answers come back delay_ms after the request (about the F10's tunnel)
    bool trace, overlap;                 // overlap: a request was sent while another was in flight (never allowed)
    std::vector<std::pair<long long, Bytes> > sent;
    std::deque<std::pair<long long, Bytes> > inbox;

    Drive(Reader& r, FakeCar& c, long long start_ms = 1)
        : reader(r), car(c), now_ms(start_ms), delay_ms(60), trace(false), overlap(false) {}

    static void hex(const char* tag, long long ms, const Bytes& b) {
        printf("%6lld.%03lld %s", ms / 1000, ms % 1000, tag);
        for (size_t i = 0; i < b.size(); ++i) printf(" %02X", b[i]);
        printf("\n");
    }

    // one 5 ms step
    void step() {
        while (!inbox.empty() && inbox.front().first <= now_ms) {
            if (trace) hex("<-", now_ms, inbox.front().second);
            reader.receive(&inbox.front().second[0], inbox.front().second.size(), now_ms);
            inbox.pop_front();
        }
        const Bytes f = reader.next(now_ms);
        if (!f.empty()) {
            if (trace) hex("->", now_ms, f);
            if (!inbox.empty()) overlap = true;
            sent.push_back(std::make_pair(now_ms, f));
            reader.sent(true, now_ms);
            const std::vector<Bytes> a = car.answer(f);
            for (size_t i = 0; i < a.size(); ++i) inbox.push_back(std::make_pair(now_ms + delay_ms * (long long)(i + 1), a[i]));
        }
        reader.tick(now_ms);
        now_ms += 5;
    }

    void runUntil(long long until_ms) { while (now_ms <= until_ms && reader.ok()) step(); }
};

}

#endif
