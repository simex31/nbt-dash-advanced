#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# NBT HUD's layouts as the service draws them, on each kind of cluster: build/preview/hud-layouts.png. With arguments: those
# only (tools/hud_preview.cpp).
set -eu
cd "$(dirname "$0")/.."
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
mkdir -p build/preview
"${CXX:-g++}" -std=gnu++98 -Wall -Wextra -Werror -I. tools/hud_preview.cpp -o "$out/hud_preview"
if [ $# -eq 0 ]; then
    for kind in f e w; do for layout in A B C D; do set -- "$@" $kind $layout 3600 6000 7 4; done; done
fi
"$out/hud_preview" "$@" > "$out/shapes"
python3 -B tools/hud_preview.py "$out/shapes" build/preview/hud-layouts.png
echo build/preview/hud-layouts.png
