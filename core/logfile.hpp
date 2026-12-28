// SPDX-License-Identifier: GPL-3.0-only
// A log that cannot fill the head unit's RAM disk. /fs/ram3 is RAM: nbt-aacp's cluster log grew 0.5 to 6 MB an hour
// and myNBT's boost reader log grew for a whole drive until it was capped (docs/FINDINGS.md). This log keeps at most
// two files of kCap bytes (the current one and .old), never logs frames, and drops lines when it cannot rotate.
#ifndef NBT_DASH_CORE_LOGFILE_HPP
#define NBT_DASH_CORE_LOGFILE_HPP

#include <stdio.h>
#include <string>
#include <sys/stat.h>

namespace dash {

class LogFile {
public:
    enum { kCap = 64 * 1024, kLineMax = 240 };

    explicit LogFile(const std::string& path, long cap = kCap) : path_(path), cap_(cap), dropped_(0) {}

    // one line, cut at kLineMax characters; false when it was dropped
    bool line(const char* text) {
        std::string s(text ? text : "");
        if (s.size() > size_t(kLineMax)) s.resize(kLineMax);
        for (size_t i = 0; i < s.size(); ++i) if (s[i] == '\n' || s[i] == '\r') s[i] = ' ';
        s += '\n';
        struct stat st;
        if (stat(path_.c_str(), &st) == 0 && st.st_size + long(s.size()) > cap_) {
            const std::string old = path_ + ".old";
            remove(old.c_str());
            if (rename(path_.c_str(), old.c_str()) != 0) { ++dropped_; return false; }
        }
        FILE* f = fopen(path_.c_str(), "a");
        if (!f) { ++dropped_; return false; }
        const bool ok = fputs(s.c_str(), f) >= 0;
        return (fclose(f) == 0 && ok) || (++dropped_, false);
    }

    unsigned dropped() const { return dropped_; }

private:
    std::string path_;
    long cap_;
    unsigned dropped_;
};

}

#endif
