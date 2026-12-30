// SPDX-License-Identifier: GPL-3.0-only
// The reader's logic without any I/O: which request goes next, what an answer means, when to give up.
// The head-unit program feeds it the clock, the page's demand and the frames from the MOST tunnel; the PC simulator
// feeds it a fake car. The rules follow what the F10 dashboard and myNBT readers settled on with real cars:
//   - one request at a time, at least 250 ms after the previous answer
//   - 2 s for an answer, 5 s from the send once the unit says "busy" (NRC 0x78)
//   - the tunnel has no transaction ID, but every answer names its unit. A frame that does not fit, an answer from the
//     wrong unit, or a refusal by the head unit while nothing is asked ends the session
//   - one lost answer does not lose a unit. A unit that does not answer in time rests for 3 s, so a late answer meets
//     no newer request (a late F303 answer would pass for another value's); what it still sends then is dropped. Then
//     it is asked again. A unit that never answered is marked silent after two misses in a row and not asked again in
//     this session: a manual car has no gearbox unit, and on some cars only the engine unit may be reachable. A
//     unit that has answered is never given up on, only asked less often (rests of 3 s, 10 s, then 60 s) until it
//     answers. A fault scan asks a unit at most twice. (The F10 reader ends the session on any timeout.)
//   - after a miss, values that have answered before go first: an identifier a unit never answers (some keep quiet
//     about an OBD PID they lack) must not look like a dead unit
//   - a refusal by the head unit (F0 63 7F 31 <nrc>) to the request in flight means it would not pass it on. "Busy"
//     (21) and "no response from the unit" (25) count as a miss. Any other: a unit that never answered is left alone
//     for the session, as in myNBT 1.3.0's fault reader ("routine-refused"); for one that has answered, only
//     that request is refused. Its fault list is then "not reachable", never "no fault codes"
//   - a control unit that refuses one identifier only puts that value aside for a while (5 s up to 5 min)
//   - fault codes are only read (19 02), never cleared
//   - the same answer can reach a client twice (one copy per receiver, nbt-aacp's MOST client notes): an exact repeat
//     of the last answer is ignored while nothing is asked, and also while a different request is in flight (the
//     three steps of a dynamic read follow each other at once, so a late copy of step 1's answer lands during step 2)
//     when it cannot be the answer to that request. A repeat that fits is taken: a refusal 7F 22 31 is the same bytes
//     for every identifier, and the same identifier asked again can give the same bytes. After a refused clear of F303
//     the define waits the usual gap, so a second copy of that refusal is not taken for the define's
//   - a second copy of a head-unit refusal, arriving while nothing is asked, is ignored the same way
//   - a head-unit refusal that arrives just after a request timed out belongs to that request: it is ignored instead
//     of ending the session
//   - a dynamic read takes only a reply of exactly the defined length: a list that was not cleared (another program's,
//     or ISTA's) makes it longer, and its first bytes would be another identifier's (myNBT 1.3.3 diagnostic-list)
//   - a DSI send that has not returned ends the session after kSendMaxMs, the same limit the reader loop uses
//   - "pending" can come from the unit (7F xx 78) or from the head unit (F0 63 7F 31 78); both wait, to 5 s at most
//   - an N57/N47 DDE may refuse to clear an empty F303 slot (Custom-ID6-Apps): the read goes on with the define
#ifndef NBT_DASH_CORE_READER_HPP
#define NBT_DASH_CORE_READER_HPP

#include "core/dtc.hpp"
#include "core/profile.hpp"

namespace dash {

enum { kGapMs = 250, kReplyMs = 2000, kPendingMs = 5000, kSendMaxMs = 5000, kLateRefusalMs = 3000,
       kQuietMs = kPendingMs - kReplyMs,   // after a miss: no answer is awaited longer than kPendingMs from its request
       kAbsentMisses = 2, kScanTries = 2 };

struct ValueState {
    long long time_ms;   // 0: no value yet
    int tenths;
    unsigned raw, failures;
    unsigned nrc;        // why the last try gave no value: the refusal, 0: raw is outside its range
    unsigned misses;     // requests in a row without any answer
    long long ready_ms;  // not read again before this
    ValueState() : time_ms(0), tenths(0), raw(0), failures(0), nrc(0), misses(0), ready_ms(0) {}
};

struct FaultResult {
    enum State { kNotRead, kRead, kRefused, kSilent, kUnreachable } state;   // kUnreachable: the head unit refused
    unsigned nrc;
    // more than kMaxDtcs came / the reply ended inside a record / the unit's availability mask has none of the asked
    // status bits, so an empty list proves nothing (myNBT 1.3.0 reads such a reply as incomplete)
    bool truncated, cut, unsure;
    std::vector<Dtc> dtcs;
    FaultResult() : state(kNotRead), nrc(0), truncated(false), cut(false), unsure(false) {}
    // only a whole reply that covers the asked statuses counts as "no fault codes"
    bool complete() const { return state == kRead && !cut && !unsure; }
};

class Reader {
public:
    explicit Reader(const Profile& profile)
        : p_(profile), mask_(0), scan_wanted_(0), scan_done_(0), scan_ms_(0), busy_(false), sending_(false),
          is_scan_(false), index_(0), step_(0), sent_ms_(0), deadline_ms_(0), due_ms_(0), turn_(0), error_(0),
          last_nrc_(0), hu_refusals_(0), hu_unit_(0), last_ms_(0), timeout_ms_(-1000000), refusal_ms_(-1000000),
          refusal_nrc_(0), ignored_(0), lost_(0), scan_tries_(0) {
        for (unsigned i = 0; i < 256; ++i) {
            silent_[i] = answered_[i] = false;
            misses_[i] = 0;
            quiet_ms_[i] = rest_ms_[i] = 0;
        }
    }

    bool ok() const { return !error_; }
    const char* error() const { return error_; }
    const ValueState& value(unsigned i) const { return values_[i]; }
    const FaultResult& faults(unsigned i) const { return faults_[i]; }
    unsigned scanDone() const { return scan_done_; }      // the id of the last finished scan
    long long scanMs() const { return scan_ms_; }
    bool waiting() const { return busy_; }
    bool sending() const { return sending_; }
    void abort(const char* why) { fail(why); }    // the caller saw the link fail
    bool silent(unsigned unit) const { return unit < 256 && silent_[unit]; }
    bool answered(unsigned unit) const { return unit < 256 && answered_[unit]; }
    unsigned lastNrc() const { return last_nrc_; }
    unsigned huRefusals() const { return hu_refusals_; }   // requests the head unit would not pass on
    unsigned huRefusedUnit() const { return hu_unit_; }     // the unit of the last of them
    unsigned ignored() const { return ignored_; }           // repeated answers and late refusals that were dropped
    unsigned lost() const { return lost_; }                 // requests that got no answer in time

    // every unit the profile reads has been given up on: the session can do nothing more. A unit only the fault scan
    // asks (a V8's second bank) says nothing until it has been asked
    bool allSilent() const {
        unsigned units = 0;
        for (unsigned i = 0; i < p_.value_count; ++i, ++units) if (!silent_[p_.values[i].unit]) return false;
        for (unsigned i = 0; i < p_.fault_count; ++i) {
            const unsigned u = p_.faults[i].unit;
            if (silent_[u]) ++units;
            else if (answered_[u] || misses_[u]) return false;
        }
        return units != 0;
    }

    // a unit an earlier session found silent (the identity run): not asked at all
    void markSilent(unsigned unit) { if (unit < 256 && !answered_[unit]) silent_[unit] = true; }
    // a unit an earlier session heard: it exists, so it is never given up on
    void markAnswered(unsigned unit) { if (unit < 256) { answered_[unit] = true; silent_[unit] = false; } }

    // mask: bit i asks for profile value i. scan: a number the page raises to ask for a new fault scan
    void want(unsigned mask, unsigned scan) {
        mask_ = p_.value_count >= 32 ? mask : mask & ((1u << p_.value_count) - 1);
        scan_wanted_ = scan;
    }

    // check the deadline; call often
    void tick(long long now_ms) {
        if (error_ || !busy_ || now_ms < deadline_ms_) return;
        if (sending_) {   // the DSI send has not returned: wait up to kSendMaxMs, then nothing is safe any more
            if (now_ms - sent_ms_ >= kSendMaxMs) fail("blocked-send");
            return;
        }
        timeout_ms_ = now_ms;
        miss(now_ms, 0);
    }

    // the next frame to send now, or an empty one. After a non-empty frame, report the send with sent()
    Bytes next(long long now_ms) {
        tick(now_ms);
        if (error_ || busy_ || now_ms < due_ms_) return Bytes();
        const bool midRead = !is_scan_ && step_ > 0;   // the 2nd or 3rd step of a dynamic read
        if (!midRead) {
            if (scan_wanted_ != scan_done_ && p_.fault_count) {
                if (!is_scan_) {
                    is_scan_ = true;
                    index_ = 0;
                    scan_tries_ = 0;
                    for (unsigned i = 0; i < unsigned(kMaxFaultUnits); ++i) faults_[i] = FaultResult();
                }
                step_ = 0;
                while (is_scan_ && silent_[p_.faults[index_].unit]) {   // known silent: no request
                    faults_[index_].state = FaultResult::kSilent;
                    nextScanUnit(now_ms);
                }
                if (!is_scan_) return Bytes();
                if (now_ms < quiet_ms_[p_.faults[index_].unit]) return Bytes();   // it missed a request just now
            } else {
                if (scan_wanted_ != scan_done_) { scan_done_ = scan_wanted_; scan_ms_ = now_ms; }  // nothing to scan
                is_scan_ = false;
                if (!pickValue(now_ms)) return Bytes();
            }
        }
        const Bytes frame = build();
        if (frame.empty()) { fail("not-allowed"); return Bytes(); }
        busy_ = sending_ = true;
        sent_ms_ = now_ms;
        deadline_ms_ = now_ms + kReplyMs;
        return frame;
    }

    void sent(bool success, long long now_ms) {
        if (error_) return;
        if (!busy_ || !sending_) { fail("send-state"); return; }
        sending_ = false;
        if (!success) fail("send");
        else if (deadline_ms_ < now_ms + kReplyMs) deadline_ms_ = now_ms + kReplyMs;
    }

    void receive(const uint8_t* frame, size_t size, long long now_ms) {
        if (error_) return;
        const Answer a = unwrap(frame, size);
        if (a.kind == Answer::kReply && silent(a.unit)) return;   // a late answer from a unit given up on
        if (size && last_.size() == size && !memcmp(&last_[0], frame, size) && now_ms - last_ms_ < 5000 &&
            (!busy_ || !fits(a))) {                               // a second copy of an answer already taken
            ++ignored_;
            return;
        }
        if (a.kind == Answer::kReply && misses_[a.unit] && (!busy_ || !fits(a))) {   // late, for a request given up on
            ++ignored_;
            return;
        }
        if (a.kind == Answer::kHuRefusal) {
            if (!busy_ && now_ms - timeout_ms_ < kLateRefusalMs) { ++ignored_; return; }   // for the request that timed out
            if (!busy_ && a.nrc == refusal_nrc_ && now_ms - refusal_ms_ < kLateRefusalMs) {   // a second copy
                ++ignored_;
                return;
            }
            if (busy_ && expired(now_ms)) { tick(now_ms); return; }   // too late for the request in flight
            if (a.nrc == 0x78) {                                   // the head unit says "pending"
                if (busy_) deadline_ms_ = sent_ms_ + kPendingMs;   // counted from the send, so it never grows
                return;
            }
            last_nrc_ = a.nrc;
            if (!busy_) { fail("hu-refusal"); return; }
            refusal_nrc_ = a.nrc;
            refusal_ms_ = now_ms;
            huRefused(a.nrc, now_ms);
            return;
        }
        if (!busy_) { fail("unexpected-reply"); return; }
        if (a.kind != Answer::kReply || a.unit != unit()) { fail("bad-frame"); return; }
        if (expired(now_ms)) { tick(now_ms); return; }
        answered_[a.unit] = true;
        unsigned nrc = 0;
        const Outcome o = classify(sid(), a.uds, nrc);
        if (o == kMalformed) { fail("bad-reply"); return; }
        if (o == kPending) { deadline_ms_ = sent_ms_ + kPendingMs; return; }
        misses_[a.unit] = 0;
        quiet_ms_[a.unit] = rest_ms_[a.unit] = 0;
        if (!is_scan_) values_[index_].misses = 0;
        last_.assign(frame, frame + size);
        last_ms_ = now_ms;
        if (is_scan_) scanAnswer(o, nrc, a.uds, now_ms);
        else valueAnswer(o, nrc, a.uds, now_ms);
    }

private:
    // too late for the request in flight? While the DSI send has not returned, the request's time has not started:
    // only kSendMaxMs counts then, and an answer that comes first is taken
    bool expired(long long now_ms) const {
        return now_ms >= deadline_ms_ && (!sending_ || now_ms - sent_ms_ >= kSendMaxMs);
    }

    unsigned unit() const { return is_scan_ ? p_.faults[index_].unit : p_.values[index_].unit; }

    // could this answer be the one to the request in flight? (a refusal 7F <sid> <nrc> fits any request of that
    // service, so the same refusal for two identifiers in a row is two answers, not a copy)
    bool fits(const Answer& a) const {
        if (a.kind != Answer::kReply || a.unit != unit()) return false;
        unsigned nrc = 0;
        const Outcome o = classify(sid(), a.uds, nrc);
        if (o == kMalformed) return false;
        if (o != kPositive) return true;
        const Bytes& u = a.uds;
        if (is_scan_) return u.size() >= 2 && u[1] == 0x02;
        const ValueDef& d = p_.values[index_];
        if (d.obd) return u.size() >= 2 && u[1] == d.did;
        if (d.dynamic && step_ < 2) return u.size() >= 2 && u[1] == (step_ == 0 ? 0x03 : 0x01);
        return u.size() >= 3 && be16(&u[1]) == (d.dynamic ? 0xF303u : d.did);
    }

    unsigned sid() const {
        if (is_scan_) return 0x19;
        const ValueDef& d = p_.values[index_];
        if (d.obd) return 0x01;
        return d.dynamic && step_ < 2 ? 0x2C : 0x22;
    }

    Bytes build() const {
        Bytes uds;
        if (is_scan_) uds = dtcRequest(p_.faults[index_].mask);
        else {
            const ValueDef& d = p_.values[index_];
            if (d.obd) {
                const uint8_t r[] = {0x01, uint8_t(d.did)};
                uds.assign(r, r + 2);
            } else if (!d.dynamic || step_ == 2) {
                const unsigned id = d.dynamic ? 0xF303 : d.did;
                const uint8_t r[] = {0x22, uint8_t(id >> 8), uint8_t(id)};
                uds.assign(r, r + 3);
            } else if (step_ == 0) {
                const uint8_t r[] = {0x2C, 0x03, 0xF3, 0x03};
                uds.assign(r, r + 4);
            } else {
                const uint8_t r[] = {0x2C, 0x01, 0xF3, 0x03, uint8_t(d.did >> 8), uint8_t(d.did),
                                     uint8_t(d.first + 1), uint8_t(d.bytes)};
                uds.assign(r, r + 8);
            }
        }
        return wrap(unit(), uds);
    }

    // the wanted value that has waited longest past its time; among equals the turn goes round. Of a unit that just
    // missed a request, the values that have answered before come first
    bool pickValue(long long now_ms) {
        int best = -1;
        bool best_known = false;
        for (unsigned k = 0; k < p_.value_count; ++k) {
            const unsigned i = (turn_ + k) % p_.value_count;
            if (!(mask_ & (1u << i)) || now_ms < values_[i].ready_ms) continue;
            const unsigned u = p_.values[i].unit;
            if (silent_[u] || now_ms < rest_ms_[u]) continue;
            const bool known = misses_[u] && values_[i].time_ms && !values_[i].misses;
            if (best < 0 || (known && !best_known) ||
                (known == best_known && values_[i].ready_ms < values_[best].ready_ms)) {
                best = int(i);
                best_known = known;
            }
        }
        if (best < 0) return false;
        index_ = unsigned(best);
        step_ = 0;
        turn_ = (index_ + 1) % p_.value_count;
        return true;
    }

    void finish(long long now_ms) {
        busy_ = sending_ = false;
        step_ = 0;
        due_ms_ = now_ms + kGapMs;
    }

    void nextScanUnit(long long now_ms) {
        scan_tries_ = 0;
        if (++index_ < p_.fault_count) return;
        is_scan_ = false;
        index_ = 0;
        scan_done_ = scan_wanted_;
        scan_ms_ = now_ms;
    }

    void putAside(long long now_ms, unsigned nrc = 0) {
        static const long long rest_ms[] = {5000, 15000, 60000, 120000, 300000};
        ValueState& v = values_[index_];
        v.ready_ms = now_ms + rest_ms[v.failures < 4 ? v.failures : 4];
        ++v.failures;
        v.nrc = nrc;
    }

    void valueAnswer(Outcome o, unsigned nrc, const Bytes& uds, long long now_ms) {
        const ValueDef& d = p_.values[index_];
        if (o == kNegative && d.dynamic && step_ == 0) {   // an empty slot may refuse to be cleared: define it anyway
            last_nrc_ = nrc;
            ++step_;
            busy_ = sending_ = false;
            due_ms_ = now_ms + kGapMs;   // a second copy of this refusal must not pass for the define's answer
            return;
        }
        if (o == kNegative) {
            last_nrc_ = nrc;
            // a refused define or read leaves F303 in an unknown state; the next read starts again with 2C 03
            putAside(now_ms, nrc);
            finish(now_ms);
            return;
        }
        if (d.dynamic && step_ < 2) {
            const unsigned want = step_ == 0 ? 0x03 : 0x01;
            if (uds.size() < 4 || uds[1] != want || be16(&uds[2]) != 0xF303) { fail("bad-reply"); return; }
            ++step_;
            busy_ = sending_ = false;
            due_ms_ = now_ms;   // the three steps of one read follow each other directly
            return;
        }
        size_t skip = 3;
        if (d.obd) {
            if (uds.size() < 2 || uds[1] != d.did) { fail("bad-reply"); return; }
            skip = 2;
        } else {
            const unsigned id = d.dynamic ? 0xF303 : d.did;
            if (uds.size() < 3 || be16(&uds[1]) != id) { fail("bad-reply"); return; }
        }
        if (d.dynamic && uds.size() != skip + d.bytes) {   // not only our field in the list: read it again from 2C 03
            putAside(now_ms);
            finish(now_ms);
            return;
        }
        ValueDef field = d;
        if (d.dynamic) field.first = 0;
        int tenths = 0;
        unsigned raw = 0;
        ValueState& v = values_[index_];
        if (field.decode(uds.size() > skip ? &uds[skip] : 0, uds.size() - skip, tenths, raw)) {
            v.time_ms = now_ms; v.tenths = tenths; v.raw = raw; v.failures = 0;
            v.ready_ms = now_ms + d.period_ms;
        } else {
            v.raw = raw;
            putAside(now_ms);   // a value that makes no sense: keep the last one, try again later
        }
        finish(now_ms);
    }

    // no answer to the request in flight (hu_nrc 0), or the head unit says it could not get one just now
    void miss(long long now_ms, unsigned hu_nrc) {
        static const long long unit_rest_ms[] = {kQuietMs, 10000, 60000};
        static const long long value_rest_ms[] = {kQuietMs, 15000, 60000, 300000};
        const unsigned u = unit();
        ++lost_;
        ++misses_[u];
        quiet_ms_[u] = now_ms + kQuietMs;
        rest_ms_[u] = now_ms + unit_rest_ms[misses_[u] < 3 ? misses_[u] - 1 : 2];
        if (!answered_[u] && misses_[u] >= unsigned(kAbsentMisses)) silent_[u] = true;
        if (!is_scan_) {
            ValueState& v = values_[index_];
            v.ready_ms = now_ms + value_rest_ms[v.misses < 3 ? v.misses : 3];
            ++v.misses;
        } else if (silent_[u] || ++scan_tries_ >= unsigned(kScanTries)) {
            scanWithout(hu_nrc, now_ms);
        }
        finish(now_ms);
    }

    // this unit's part of the scan ends without a list
    void scanWithout(unsigned hu_nrc, long long now_ms) {
        faults_[index_].state = hu_nrc ? FaultResult::kUnreachable : FaultResult::kSilent;
        faults_[index_].nrc = hu_nrc;
        nextScanUnit(now_ms);
    }

    // the head unit would not pass the request in flight on
    void huRefused(unsigned nrc, long long now_ms) {
        const unsigned u = unit();
        ++hu_refusals_;
        hu_unit_ = u;
        if (nrc == 0x21 || nrc == 0x25) { miss(now_ms, nrc); return; }
        if (!answered_[u]) silent_[u] = true;   // never heard: out of reach for the session
        if (is_scan_) scanWithout(nrc, now_ms);
        else putAside(now_ms, nrc);
        finish(now_ms);
    }

    void scanAnswer(Outcome o, unsigned nrc, const Bytes& uds, long long now_ms) {
        FaultResult& r = faults_[index_];
        if (o == kNegative) { r.state = FaultResult::kRefused; r.nrc = nrc; last_nrc_ = nrc; }
        else if (parseDtcs(uds, r.dtcs, r.truncated, r.cut)) {
            r.state = FaultResult::kRead;
            r.unsure = (uds[2] & p_.faults[index_].mask) == 0;
        }
        else { fail("bad-dtc-reply"); return; }
        finish(now_ms);
        nextScanUnit(now_ms);
    }

    void fail(const char* why) { if (!error_) error_ = why; busy_ = false; }

    const Profile p_;   // a copy: a Reader never depends on the lifetime of the caller's profile
    ValueState values_[kMaxValues];
    FaultResult faults_[kMaxFaultUnits];
    bool silent_[256], answered_[256];
    unsigned mask_, scan_wanted_, scan_done_;
    long long scan_ms_;
    bool busy_, sending_, is_scan_;
    unsigned index_, step_;
    long long sent_ms_, deadline_ms_, due_ms_;
    unsigned turn_;
    const char* error_;
    unsigned last_nrc_, hu_refusals_, hu_unit_;
    Bytes last_;
    long long last_ms_, timeout_ms_, refusal_ms_;   // refusal_: the last head-unit refusal taken
    unsigned refusal_nrc_;
    unsigned ignored_, lost_, scan_tries_;
    unsigned misses_[256];                    // per unit: requests in a row without an answer
    long long quiet_ms_[256], rest_ms_[256];  // per unit: nothing at all, and no values, before this
};

}

#endif
