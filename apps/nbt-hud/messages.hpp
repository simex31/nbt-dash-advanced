// SPDX-License-Identifier: GPL-3.0-only
// The MOST messages nbt-hud hears and sends, where they go, and the log: what its parts share.
#ifndef APPS_NBT_HUD_MESSAGES_HPP
#define APPS_NBT_HUD_MESSAGES_HPP

#include <stdint.h>
#include <vector>

namespace hud {

struct In {                       // a message heard on MOST (a copy: the DSI buffer is gone after the callback)
    uint16_t src, dst;
    uint8_t fblock, inst;
    uint16_t fkt;
    uint8_t op;
    std::vector<uint8_t> data;
};

struct Out {                      // a message to send (platform/most-dsi/most/msg.hpp Msg, without the client's fields)
    uint16_t dst;
    uint8_t fblock, inst;
    uint16_t fkt;
    uint8_t op;
    uint32_t tx, varTag;
    std::vector<uint8_t> data;
};

class Sink {                      // where Out goes: the MOST client in the car, a list in the tests
public:
    virtual ~Sink() {}
    virtual void send(const Out& m) = 0;
    virtual unsigned waiting() { return 0; }   // commands not sent yet: the dial is not drawn on top of them
    virtual unsigned drop() { return 0; }                     // what waits is given up (App::cutRedraw): how many
};

class Log {
public:
    virtual ~Log() {}
    virtual void line(const char* text) = 0;
};

const uint8_t kVehicle = 0x05, kTerminal = 0x82, kNavStd = 0x52;
const uint16_t kEngineSpeed2 = 0x0CD0;
const uint16_t kKombiUsual = 0x0101;
const uint16_t kNavSize = 0x0CFF;      // 52/00: the drawing area's size, told by the cluster (a SetGet)
enum { kOpSet = 0x0, kOpStart = 0x0, kOpGet = 0x1, kOpSetGet = 0x2, kOpStartResultAck = 0x6, kOpErrorAck = 0x9, kOpStatus = 0xC, kOpResultAck = 0xD,
       kOpError = 0xF };

inline void put16(std::vector<uint8_t>& b, unsigned v) { b.push_back(uint8_t(v >> 8)); b.push_back(uint8_t(v)); }

}
#endif
