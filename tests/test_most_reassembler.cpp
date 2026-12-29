// SPDX-License-Identifier: GPL-3.0-only
// Segmented MOST messages joined again (platform/most-dsi/most/reassembler.hpp), and the limits that keep a car's traffic
// from filling memory.
#include "most/reassembler.hpp"
#include <stdio.h>
#include <string>

using namespace nbt::most;

static int checks, failed;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static View part(uint16_t fkt, const std::string& data, uint32_t varVal = 19) {
    View m;
    memset(&m, 0, sizeof m);
    m.txType = 1; m.varTag = 2; m.varVal = varVal;
    m.dst = 0x0101; m.src = 0x2002; m.fblock = 0x82; m.fkt = fkt; m.op = 0x0C;
    m.data = reinterpret_cast<const uint8_t*>(data.data()); m.len = data.size();
    return m;
}
static Reassembler::Result feed(Reassembler& r, uint16_t fkt, MsgClass c, const std::string& data, View& out) {
    return r.feed(part(fkt, data, 19 + (c - kSegFirst)), c, out);
}
static bool is(const View& m, const std::string& data) { return m.len == data.size() && !memcmp(m.data, data.data(), m.len); }

int main() {
    View out;
    {
        Reassembler r;
        CHECK(classify(part(1, "", 19)) == kSegFirst && classify(part(1, "", 20)) == kSegMiddle && classify(part(1, "", 21)) == kSegLast);
        CHECK(feed(r, 1, kSegFirst, "abc", out) == Reassembler::kPending);
        CHECK(feed(r, 1, kSegMiddle, "de", out) == Reassembler::kPending);
        CHECK(feed(r, 1, kSegLast, "f", out) == Reassembler::kJoined && is(out, "abcdef"));
        CHECK(out.fkt == 1 && out.src == 0x2002 && out.dst == 0x0101 && classify(out) == kNormal);
        CHECK(feed(r, 1, kSegLast, "f", out) == Reassembler::kLost);                    // it is over
        CHECK(feed(r, 1, kSegMiddle, "x", out) == Reassembler::kLost);                  // no first one
        // two messages at once, and the same one to another receiver, stay apart
        const std::string other = "3";
        View copy = part(1, other); copy.dst = 0x0202;
        feed(r, 1, kSegFirst, "1", out); feed(r, 2, kSegFirst, "2", out);
        CHECK(r.feed(copy, kSegFirst, out) == Reassembler::kPending);
        CHECK(feed(r, 2, kSegLast, "b", out) == Reassembler::kJoined && is(out, "2b"));
        CHECK(feed(r, 1, kSegLast, "a", out) == Reassembler::kJoined && is(out, "1a"));
        CHECK(r.feed(copy, kSegLast, out) == Reassembler::kJoined && is(out, "33") && out.dst == 0x0202);
        // a first one again starts over; one without bytes is a message too
        feed(r, 1, kSegFirst, "old", out); feed(r, 1, kSegFirst, "new", out);
        CHECK(feed(r, 1, kSegLast, "", out) == Reassembler::kJoined && is(out, "new"));
        feed(r, 1, kSegFirst, "", out);
        CHECK(feed(r, 1, kSegLast, "", out) == Reassembler::kJoined && out.len == 0);
        CHECK(r.evicted() == 0);
    }
    {
        // a message as long as the cap is joined; one byte more and it is given up, with what follows of it
        Reassembler r;
        const std::string most(Reassembler::kMaxPayload - 1, 'm');
        feed(r, 1, kSegFirst, most, out);
        CHECK(feed(r, 1, kSegLast, "z", out) == Reassembler::kJoined && is(out, most + "z"));
        feed(r, 1, kSegFirst, most, out);
        CHECK(feed(r, 1, kSegMiddle, "zz", out) == Reassembler::kLost && feed(r, 1, kSegLast, "z", out) == Reassembler::kLost);
        CHECK(feed(r, 1, kSegFirst, most + "zz", out) == Reassembler::kLost && feed(r, 1, kSegLast, "z", out) == Reassembler::kLost);
        CHECK(r.evicted() == 0);
    }
    {
        // more unfinished messages than slots: the oldest goes, the others are joined
        Reassembler r;
        const int n = Reassembler::kSlots + 1;
        for (int i = 0; i < n; ++i) CHECK(feed(r, uint16_t(i), kSegFirst, "f", out) == Reassembler::kPending);
        CHECK(r.evicted() == 1 && feed(r, 0, kSegLast, "l", out) == Reassembler::kLost);
        for (int i = 1; i < n; ++i) CHECK(feed(r, uint16_t(i), kSegLast, "l", out) == Reassembler::kJoined && is(out, "fl"));
    }
    printf("%d segmented message checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
