// SPDX-License-Identifier: GPL-3.0-only
// The reboot's diagnosis frames (platform/idrive/reboot/hsfz.h) against a pretend server: what each answer gives, and that
// no answer writes past the caller's buffer. The socket's calls are stood in, so nothing waits and nothing is sent.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/time.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <string>

static std::string g_in, g_out;       // what the server will say, and what it was sent
static size_t g_at;
static int g_slept;
static int g_interrupts;              // so many calls end with EINTR first
static bool g_closes;                 // at the end of what it says the server closes
static bool interrupted() { if (!g_interrupts) return false; --g_interrupts; errno = EINTR; return true; }
static int fakeSelect(int, fd_set* in, fd_set*, fd_set*, timeval*) {
    if (interrupted()) return -1;
    return !in || g_closes || g_at < g_in.size();
}
static ssize_t fakeRead(int, void* to, size_t n) {
    if (interrupted()) return -1;
    const size_t left = g_in.size() - g_at;
    if (n > left) n = left;
    if (n > 100) n = 100;                                 // TCP hands out pieces
    memcpy(to, g_in.data() + g_at, n);
    g_at += n;
    return ssize_t(n);
}
static ssize_t fakeWrite(int, const void* from, size_t n) {
    if (interrupted()) return -1;
    g_out.append(static_cast<const char*>(from), n);
    return ssize_t(n);
}
static unsigned fakeSleep(unsigned) { ++g_slept; return 0; }
#define select fakeSelect
#define read fakeRead
#define write fakeWrite
#define sleep fakeSleep
#include "platform/idrive/reboot/hsfz.h"
#undef select
#undef read
#undef write
#undef sleep

static int checks, failed;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static std::string bytes(const char* s, size_t n) { return std::string(s, n); }
static std::string frame(unsigned control, const std::string& payload) {
    const unsigned n = unsigned(payload.size());
    const char head[6] = {char(n >> 24), char(n >> 16), char(n >> 8), char(n), char(control >> 8), char(control)};
    return std::string(head, 6) + payload;
}
static std::string answer(const std::string& uds) { return frame(1, bytes("\x63\xF4", 2) + uds); }

enum { kCap = 64, kGuard = 16 };
static unsigned char g_resp[kCap + kGuard];
static int ask(const std::string& server) {
    static const unsigned char reset[2] = {0x11, 0x01};
    g_in = server; g_at = 0; g_out.clear(); g_slept = 0;
    memset(g_resp, 0xA5, sizeof g_resp);
    return hsfz_request(3, reset, sizeof reset, g_resp, kCap, 1000, NULL);
}
static bool guarded() {
    for (int i = kCap; i < kCap + kGuard; ++i) if (g_resp[i] != 0xA5) return false;
    return true;
}

int main() {
    const std::string request = bytes("\0\0\0\x04\0\x01\xF4\x63\x11\x01", 10), accepted = bytes("\x51\x01", 2);
    CHECK(ask(answer(accepted)) == 2 && g_resp[0] == 0x51 && g_resp[1] == 0x01 && g_out == request);
    // its acknowledgement, an alive check and "wait" come first
    CHECK(ask(frame(2, bytes("\xF4\x63\x11\x01", 4)) + frame(0x12, "") + answer("\x7F\x11\x78") + answer(accepted)) == 2);
    CHECK(g_out == request + bytes("\0\0\0\x02\0\x13\0\xF4", 8));
    CHECK(ask(answer("\x7F\x11\x22")) == 3 && g_resp[2] == 0x22);
    CHECK(ask(answer("\x7F\x11\x21") + answer(accepted)) == 2 && g_out == request + request && g_slept == 1);
    CHECK(ask(frame(0x40, "")) == HSFZ_ERR_SERVER);
    CHECK(ask("") == HSFZ_ERR_TIMEOUT);
    CHECK(ask(answer(accepted).substr(0, 7)) == HSFZ_ERR_TIMEOUT);
    g_closes = true;
    CHECK(ask("") == HSFZ_ERR_CLOSED);
    CHECK(ask(answer(accepted).substr(0, 7)) == HSFZ_ERR_CLOSED);
    g_closes = false;

    // another ECU's frame, one for another tester, and a refusal of another service are passed over
    CHECK(ask(frame(1, bytes("\x12\xF4\x7F\x11\x22", 5)) + frame(1, bytes("\x63\xF1\x7F\x11\x22", 5)) +
              answer("\x7F\x22\x31") + answer(accepted)) == 2 && g_resp[0] == 0x51);
    // interrupted calls are made again
    g_interrupts = 5;
    CHECK(ask(answer(accepted)) == 2 && g_out == request && !g_interrupts);
    // "wait" without end is given up
    std::string waits;
    for (int i = 0; i <= HSFZ_PENDING_MAX; ++i) waits += answer("\x7F\x11\x78");
    CHECK(ask(waits + answer(accepted)) == HSFZ_ERR_TIMEOUT);

    // a frame that just fits the buffer with its two address bytes, and those that do not, of every kind
    CHECK(ask(answer(std::string(kCap - 2, 'x'))) == kCap - 2 && guarded());
    for (unsigned over = 1; over <= 3; ++over) {
        CHECK(ask(answer(std::string(kCap - 2 + over, 'x'))) == HSFZ_ERR_FRAME && guarded());
        CHECK(ask(frame(2, std::string(kCap + over, 'x'))) == HSFZ_ERR_FRAME && guarded());
    }
    CHECK(ask(bytes("\xFF\xFF\xFF\xFF\0\x01", 6) + std::string(200, 'x')) == HSFZ_ERR_FRAME && guarded());

    CHECK(std::string(hsfz_error(HSFZ_ERR_FRAME)) == "bad frame");
    char why[96];
    CHECK(hsfz_connect("127.0.0.1", 1, 10, why, sizeof why) != -2);      // built and called; a PC has no such server
    printf("%d reboot frame checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
