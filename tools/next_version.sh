#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The version a push to main gets (.github/workflows/build.yml): the highest v<a>.<b>.<c> tag with its last number one
# higher, or 0.1.0 without one. A commit that already has such a tag keeps that version, so a run started again does
# not make a second release. Other tags (toolchain, v1.0.0-test) do not count.
# usage: git ls-remote --tags origin | sh tools/next_version.sh <commit>
set -eu
awk -v commit="$1" '
    { name = $2; sub(/\^\{\}$/, "", name) }
    name !~ /^refs\/tags\/v[0-9]+\.[0-9]+\.[0-9]+$/ { next }
    {
        sub(/^refs\/tags\/v/, "", name)
        split(name, n, ".")
        if ($1 == commit) own = name
        if (!found || n[1]+0 > a || (n[1]+0 == a && (n[2]+0 > b || (n[2]+0 == b && n[3]+0 > c)))) {
            a = n[1]+0; b = n[2]+0; c = n[3]+0; found = 1
        }
    }
    END { if (own != "") print own; else if (found) print a "." b "." (c + 1); else print "0.1.0" }'
