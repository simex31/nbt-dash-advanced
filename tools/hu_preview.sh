#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# NBT Dash's head unit page as the page code draws it: a test picks a picture for every model per scene, the layout
# makes the description and the pictures, and page_preview.py puts them together. Writes build/preview/hu-*.png. NBT
# HUD's page has only iDrive's own rows: see it in the emulator. The READMEs' pictures are from there and the car.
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
ls build/preview/hu-*.png
