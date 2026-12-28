#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Both apps' head unit pages as the page code draws them: a test picks a picture for every model per scene, the layout
# makes the description and the pictures, and page_preview.py puts them together. Writes build/preview/hu-*.png (NBT
# Dash) and build/preview/hud-*.png (NBT HUD). The READMEs' pictures are from the emulator and the car (docs/images).
set -eu
cd "$(dirname "$0")/.."
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
mkdir -p "$out/scenes" build/preview
"${CXX:-g++}" -std=gnu++98 -Wall -Wextra -Werror -I. tests/test_page_model.cpp -o "$out/test_page_model"
"$out/test_page_model" "$out/scenes"
cp apps/nbt-dash/page/plan.hpp "$out/plan.hpp"
python3 -B apps/nbt-dash/panel/layout.py "$out/layout" --pictures
cp "$out/plan.hpp" apps/nbt-dash/page/plan.hpp
python3 -B tools/page_preview.py "$out/layout" "$out/scenes" "$out/png" > /dev/null
for scene in diesel diesel-split diesel-hot dpf dpf-split faults faults-split faults-none faults-unreachable waiting; do cp "$out/png/$scene.png" "build/preview/hu-$scene.png"; done
mkdir -p "$out/hud-scenes"
"${CXX:-g++}" -std=gnu++11 -Wall -Wextra -Werror -Wno-missing-field-initializers -I. tests/test_hud_page_host.cpp \
    -lpthread -o "$out/test_hud_page"
"$out/test_hud_page" "$out/hud-scenes"
cp apps/nbt-hud/page/plan.hpp "$out/hud-plan.hpp"
python3 -B apps/nbt-hud/panel/layout.py "$out/hud-layout" --pictures
cp "$out/hud-plan.hpp" apps/nbt-hud/page/plan.hpp
python3 -B tools/page_preview.py "$out/hud-layout" "$out/hud-scenes" "$out/hud-png" > /dev/null
for scene in drawing drawing-split listening phone; do cp "$out/hud-png/$scene.png" "build/preview/hud-$scene.png"; done
ls build/preview/hu-*.png build/preview/hud-*.png
