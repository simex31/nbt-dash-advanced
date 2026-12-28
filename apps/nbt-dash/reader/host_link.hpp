// SPDX-License-Identifier: GPL-3.0-only
// The link to a pretend car (sim/fake_car.hpp), for the reader's PC build and tests: answers arrive delay_ms after the
// request, the registration after ready_ms, and a send can be made to stay pending to test a blocked DSI send.
#ifndef APPS_NBT_DASH_READER_HOST_LINK_HPP
#define APPS_NBT_DASH_READER_HOST_LINK_HPP

#include "apps/nbt-dash/reader/link.hpp"
#include "sim/fake_car.hpp"
#include <deque>
#include <stdio.h>

namespace dash {

class HostLink : public Link {
    FakeCar& car_;
    const long long& now_;

public:
    explicit HostLink(FakeCar& car, const long long& clock_ms)
        : car_(car), now_(clock_ms), delay_ms(60), ready_ms(300), never_ready(false), never_registered(false), stall_sends(false),
          send_ms(0), started_ms_(-1), state_(0), in_flight_(0), sent_at_(0), max_queue_(0), starts_(0) {}

    long long delay_ms, ready_ms;
    bool never_ready, never_registered, stall_sends;   // never_registered: the MOST server never answers
    long long send_ms;   // how long a send takes to return; longer than delay_ms: the answer comes first (MOST)

    bool start() { ++starts_; started_ms_ = now_; return true; }
    bool ready() { return !never_ready && started_ms_ >= 0 && now_ - started_ms_ >= ready_ms; }
    bool registered() { return !never_registered && started_ms_ >= 0; }
    bool send(const Bytes& frame) {
        if (!ready() || in_flight_) return false;
        state_ = stall_sends ? 0 : 1;
        in_flight_ = 1;
        sent_at_ = now_ + send_ms;
        const std::vector<Bytes> a = car_.answer(frame);
        for (size_t i = 0; i < a.size(); ++i) inbox_.push_back(std::make_pair(now_ + delay_ms * (long long)(i + 1), a[i]));
        if (inbox_.size() > max_queue_) max_queue_ = inbox_.size();
        return true;
    }
    int sent() { if (state_ == 0 || now_ < sent_at_) return 0; in_flight_ = 0; return state_; }
    bool take(Bytes& frame) {
        if (inbox_.empty() || inbox_.front().first > now_) return false;
        frame = inbox_.front().second;
        inbox_.pop_front();
        return true;
    }
    const char* failure() { return 0; }
    void counters(char* line, unsigned size) { snprintf(line, size, "pretend car, queue peak %u", unsigned(max_queue_)); }
    unsigned starts() const { return starts_; }

private:
    long long started_ms_;
    int state_, in_flight_;
    long long sent_at_;
    std::deque<std::pair<long long, Bytes> > inbox_;
    size_t max_queue_;
    unsigned starts_;
};

}

#endif
