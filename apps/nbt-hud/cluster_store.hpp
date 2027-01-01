// SPDX-License-Identifier: GPL-3.0-only
// The recognised cluster on flash (the install folder's "cluster" file, one line: cluster.hpp), written only when it
// changes. Another kind of cluster than the install has drawn on takes every draw guard's proof with it, first: what was
// proven on one says nothing about another, and a power cut between the two must not leave the old proof beside the new type.
#ifndef APPS_NBT_HUD_CLUSTER_STORE_HPP
#define APPS_NBT_HUD_CLUSTER_STORE_HPP

#include "apps/nbt-hud/draw_guard.hpp"
#include "apps/nbt-hud/hud.hpp"

namespace hud {

class ClusterFile : public ClusterStore {
public:
    // before: a mark that says "taken for a 6WA-full so far", needless once the type is written
    ClusterFile(const char* directory, const char* path, const char* temporary, DrawGuard* const* guards, unsigned count, const char* before = 0)
        : directory_(directory), path_(path), temporary_(temporary), before_(before), guards_(guards), count_(count) {}

    static Cluster load(const char* path) {
        FILE* f = fopen(path, "r");
        if (!f) return Cluster();
        char b[64];
        const size_t n = fread(b, 1, sizeof b - 1, f);
        fclose(f);
        return parseCluster(std::string(b, n));
    }

    bool save(const Cluster& c, bool other) {
        for (unsigned i = 0; other && i < count_; ++i) if (!guards_[i]->reset()) return false;
        if (!page_guard::write_file(directory_, path_, temporary_, clusterLine(c).c_str())) return false;
        if (before_ && unlink(before_) == 0) page_guard::sync_directory(directory_);
        return true;
    }

private:
    const char *directory_, *path_, *temporary_, *before_;
    DrawGuard* const* guards_;
    unsigned count_;
};

}
#endif
