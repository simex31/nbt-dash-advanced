// SPDX-License-Identifier: GPL-3.0-only
// Pretend cars behind the head unit's tunnel, for the PC: they answer 22, 2C, 01 and 19 02 the way the frames in the
// F10 dashboard's code expect, with identities, values and fault codes you set. They refuse everything else with NRC
// 0x11, and count any request the app should never send, so the tests can prove that none was sent.
#ifndef NBT_DASH_SIM_FAKE_CAR_HPP
#define NBT_DASH_SIM_FAKE_CAR_HPP

#include "core/dtc.hpp"
#include <map>
#include <string>

namespace dash {

struct FakeUnit {
    unsigned index;                       // the answer to 22 F150; 0 = refuses F150
    std::map<unsigned, Bytes> dids;       // DID -> data after 62 xx xx
    std::map<unsigned, unsigned> refuse;  // DID -> NRC
    std::map<unsigned, Bytes> obd;        // PID -> data after 41 pp
    std::vector<Dtc> dtcs;
    unsigned dtc_nrc;                     // non-zero: refuse 19 02 with this NRC
    unsigned busy;                        // answer this many 7F xx 78 before the real answer
    bool silent;                          // never answers
    bool plain_refused;                   // a DDE 7: live values only through F303 (plain 22 -> 7F 22 31)
    unsigned cut;                         // drop this many bytes from the end of the 59 02 answer
    unsigned avail;                       // the availability mask in the 59 02 answer
    unsigned hu_nrc;                      // non-zero: the head unit will not pass requests to this unit on
    unsigned lose;                        // the next answers that get lost on the way
    std::map<unsigned, bool> mute_pid;    // OBD PIDs it keeps quiet about
    FakeUnit() : index(0), dtc_nrc(0), busy(0), silent(false), plain_refused(false), cut(0), avail(0xFF), hu_nrc(0),
                 lose(0) {}
};

class FakeCar {
public:
    std::map<unsigned, FakeUnit> units;
    unsigned forbidden;      // requests outside dash::allowed()
    unsigned requests, scans;   // scans: 19 02 requests
    bool hu_refuses;         // the head unit refuses every request (F0 63 7F 31 22)

    FakeCar() : forbidden(0), requests(0), scans(0), hu_refuses(false), dyn_unit_(0), dyn_did_(0), dyn_first_(0), dyn_bytes_(0) {}

    // the frames that come back for one request frame, in order (busy answers first)
    std::vector<Bytes> answer(const Bytes& frame) {
        std::vector<Bytes> out;
        ++requests;
        if (frame.size() < 10 || frame[0] != 0x63 || frame[1] != 0xF0 || frame[2] != 0x31) { ++forbidden; return out; }
        const unsigned unit = frame[6];
        const Bytes uds(frame.begin() + 9, frame.end());
        if (be16(&frame[7]) != uds.size() || !allowed(uds)) { ++forbidden; return out; }
        if (uds[0] == 0x19) ++scans;
        if (hu_refuses) { const uint8_t r[] = {0xF0, 0x63, 0x7F, 0x31, 0x22}; out.push_back(Bytes(r, r + 5)); return out; }
        std::map<unsigned, FakeUnit>::iterator it = units.find(unit);
        if (it == units.end() || it->second.silent) return out;
        FakeUnit& u = it->second;
        if (u.lose) { --u.lose; return out; }
        if (uds[0] == 0x01 && u.mute_pid.count(uds[1])) return out;
        if (u.hu_nrc) { const uint8_t r[] = {0xF0, 0x63, 0x7F, 0x31, uint8_t(u.hu_nrc)}; out.push_back(Bytes(r, r + 5)); return out; }
        for (unsigned i = 0; i < u.busy; ++i) out.push_back(reply(unit, negative(uds[0], 0x78)));
        out.push_back(reply(unit, respond(unit, u, uds)));
        return out;
    }

    static Bytes reply(unsigned unit, const Bytes& uds) {
        const uint8_t head[9] = {0xF0, 0x63, 0x71, 0x01, 0x0F, 0x0B, uint8_t(unit), uint8_t(uds.size() >> 8),
                                 uint8_t(uds.size())};
        Bytes b(head, head + 9);
        b.insert(b.end(), uds.begin(), uds.end());
        return b;
    }

private:
    static Bytes negative(unsigned sid, unsigned nrc) {
        Bytes b(3);
        b[0] = 0x7F; b[1] = uint8_t(sid); b[2] = uint8_t(nrc);
        return b;
    }

    Bytes respond(unsigned unit, FakeUnit& u, const Bytes& uds) {
        if (uds[0] == 0x19) {
            if (u.dtc_nrc) return negative(0x19, u.dtc_nrc);
            Bytes b;
            b.push_back(0x59); b.push_back(0x02); b.push_back(uint8_t(u.avail));
            for (size_t i = 0; i < u.dtcs.size(); ++i) {
                if (!(u.dtcs[i].status & uds[2])) continue;
                b.push_back(uint8_t(u.dtcs[i].code >> 16)); b.push_back(uint8_t(u.dtcs[i].code >> 8));
                b.push_back(uint8_t(u.dtcs[i].code)); b.push_back(uint8_t(u.dtcs[i].status));
            }
            if (u.cut && u.cut < b.size() - 3) b.resize(b.size() - u.cut);
            return b;
        }
        if (uds[0] == 0x01) {
            if (!u.obd.count(uds[1])) return negative(0x01, 0x12);
            Bytes b;
            b.push_back(0x41); b.push_back(uds[1]);
            b.insert(b.end(), u.obd[uds[1]].begin(), u.obd[uds[1]].end());
            return b;
        }
        if (uds[0] == 0x2C) {
            if (uds[1] == 0x03) { dyn_unit_ = 0; }
            else { dyn_unit_ = unit; dyn_did_ = be16(&uds[4]); dyn_first_ = uds[6] - 1u; dyn_bytes_ = uds[7]; }
            Bytes b(uds.begin(), uds.begin() + 4);
            b[0] = 0x6C;
            return b;
        }
        const unsigned did = be16(&uds[1]);
        Bytes data;
        if (did == 0xF150) {
            if (!u.index) return negative(0x22, 0x31);
            data = Bytes(3);
            data[0] = uint8_t(u.index >> 16); data[1] = uint8_t(u.index >> 8); data[2] = uint8_t(u.index);
        } else if (did == 0xF303) {
            if (dyn_unit_ != unit || !u.dids.count(dyn_did_)) return negative(0x22, 0x31);
            const Bytes& src = u.dids[dyn_did_];
            if (dyn_first_ + dyn_bytes_ > src.size()) return negative(0x22, 0x31);
            data.assign(src.begin() + dyn_first_, src.begin() + dyn_first_ + dyn_bytes_);
        } else {
            if (u.refuse.count(did)) return negative(0x22, u.refuse[did]);
            if (u.plain_refused || !u.dids.count(did)) return negative(0x22, 0x31);
            data = u.dids[did];
        }
        Bytes b;
        b.push_back(0x62); b.push_back(uint8_t(did >> 8)); b.push_back(uint8_t(did));
        b.insert(b.end(), data.begin(), data.end());
        return b;
    }

    unsigned dyn_unit_, dyn_did_, dyn_first_, dyn_bytes_;
};

inline Bytes be(unsigned value, unsigned bytes) {
    Bytes b(bytes);
    for (unsigned i = 0; i < bytes; ++i) b[i] = uint8_t(value >> (8 * (bytes - 1 - i)));
    return b;
}

inline unsigned rawOf(double value, double mul, double add) { return unsigned((value - add) / mul + 0.5); }

// SAE J1979 diesel PIDs: 7A DPF pressure, 7C DPF temperatures, 8B aftertreatment status
inline void dpfObd(FakeUnit& e, double dp_hpa, double inlet_c, bool regen) {
    Bytes p7a(1, 0x01);                                      // only the bank 1 difference is supported
    Bytes v = be(unsigned(int(dp_hpa * 10 + 0.5)) & 0xFFFF, 2);
    p7a.insert(p7a.end(), v.begin(), v.end());
    p7a.resize(7, 0);
    e.obd[0x7A] = p7a;
    Bytes p7c(1, 0x01);
    v = be(unsigned((inlet_c + 40) * 10 + 0.5), 2);
    p7c.insert(p7c.end(), v.begin(), v.end());
    p7c.resize(9, 0);
    e.obd[0x7C] = p7c;
    Bytes p8b(7, 0);
    p8b[0] = 0x03;
    p8b[1] = regen ? 0x03 : 0x00;
    e.obd[0x8B] = p8b;
}

// An 8-speed gearbox in third, oil at 72 C
inline void zf8hp(FakeCar& car, unsigned index) {
    FakeUnit& egs = car.units[0x18];
    egs.index = index;
    egs.dids[0xDA2E] = be(3, 2);
    egs.dids[0xDA12] = be(48 + 72, 2);
    egs.dtcs.push_back(Dtc(0x4F5A61, kPendingDtc));
}

// The pretend cars of the simulator, warmed up at idle. Identities are rows of profiles/index.cfg; every value and
// every fault code is made up for the demo (none is a real BMW code or a measurement).
//   f15-30d   F15 30d: N57 DDE (D73N57E0) refusing plain live reads, 8-speed gearbox (GKEB23TU)
//   f10-520d  F10 520d: N47 DDE (D72N47A0), 8-speed (GSB231)
//   f30-328i  F30 328i manual: N20 DME (MEVD1724), no gearbox unit
//   f15-50i   F15 50i: N63TU, two engine units (0x12, 0x13), 8-speed
//   unknown   an engine unit that refuses 22 F150; the gearbox does not answer at all
inline bool sampleCar(const std::string& name, FakeCar& car) {
    car = FakeCar();
    FakeUnit& e = car.units[0x12];
    e.dtcs.push_back(Dtc(0xA1B2C3, kConfirmed | kFailedSinceClear));
    e.dtcs.push_back(Dtc(0x0D1E2F, kConfirmed | kTestFailed | kWarningLamp));
    if (name == "f15-30d") {
        e.index = 0x0F1EF0;
        e.plain_refused = true;
        e.dids[0x4841] = be(rawOf(1118, 0.091554, 0), 2);   // 0.1 bar above ambient
        e.dids[0x4CF0] = be(rawOf(1008, 0.030518, 0), 2);
        e.dids[0x4748] = be(rawOf(285, 0.045777, 0), 2);
        e.dids[0x4846] = be(rawOf(25, 0.1, -273.14), 2);   // intake air, the row the N57 file now reads (was 520F)
        e.dids[0x4F7B] = be(71 + 40, 1);
        e.dids[0x44BE] = be(rawOf(21.7, 0.015259, 0), 2);  // the DPF, as in the N57's tables
        e.dids[0x44F8] = be(rawOf(14.2, 0.045777, -1000), 2);
        e.dids[0x44BF] = be(286400, 4);
        e.dids[0x44EF] = be(rawOf(248, 0.031281, -50), 2);
        e.dids[0x4517] = be(rawOf(94, 0.01, -100), 2);      // the engine's own oil sensor
        e.dids[0x467E] = be(0x100001, 4);                    // the operating mode: no regeneration
        dpfObd(e, 14.6, 251, false);
        zf8hp(car, 0x0F14B8);
    } else if (name == "f10-520d") {
        e.index = 0x0F1920;
        e.plain_refused = true;
        e.dids[0x44BE] = be(rawOf(18.4, 0.015259, 0), 2);
        e.dids[0x44F8] = be(rawOf(12.5, 0.045777, -1000), 2);
        e.dids[0x44BF] = be(412300, 4);
        e.dids[0x44EF] = be(rawOf(236, 0.031281, -50), 2);
        e.dids[0x4517] = be(rawOf(91, 0.01, -100), 2);
        e.dids[0x467E] = be(0x140002, 4);                    // bit 1: a regeneration is running
        e.dids[0x4841] = be(rawOf(1110, 0.091554, 0), 2);
        e.dids[0x4CF0] = be(rawOf(1008, 0.030518, 0), 2);
        e.dids[0x4F7B] = be(70 + 40, 1);
        dpfObd(e, 12.5, 236, true);                          // a regeneration is running
        zf8hp(car, 0x0F14B0);
    } else if (name == "f30-328i") {
        e.index = 0x0F1810;
        e.dids[0x580F] = be(rawOf(31, 0.75, -48), 1);
        e.dids[0x586F] = be(2150, 2);                        // 2.15 bar
        e.obd[0x0B] = be(35, 1);                             // 35 kPa: throttled at idle
        e.obd[0x33] = be(100, 1);
    } else if (name == "f15-50i") {
        e.index = 0x0F1A20;
        e.dids[0x580F] = be(rawOf(28, 0.75, -48), 1);
        e.dids[0x586F] = be(2900, 2);
        FakeUnit& bank2 = car.units[0x13];
        bank2.index = 0x0F1A20;
        bank2.dtcs.push_back(Dtc(0x2B3C4D, kConfirmed));
        zf8hp(car, 0x0F14B8);
    } else if (name == "unknown") {
        e.index = 0;
        e.obd[0x0B] = be(101, 1);
        e.obd[0x33] = be(100, 1);
        e.obd[0x0F] = be(24 + 40, 1);
        car.units[0x18].silent = true;
    } else {
        return false;
    }
    return true;
}

}

#endif
