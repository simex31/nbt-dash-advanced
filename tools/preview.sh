#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Run the reader against one pretend car, show every frame, and draw both screens into build/preview.
# usage: tools/preview.sh <car> [car.cfg]     cars: f15-30d f10-520d f30-328i f15-50i unknown
set -eu
cd "$(dirname "$0")/.."
car="${1:?usage: tools/preview.sh <car> [car.cfg]}"
CXX="${CXX:-g++}"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"$CXX" -std=c++11 -Wall -Wextra -Werror -I. sim/sim_reader.cpp -o "$out/sim_reader"
"$out/sim_reader" "$car" profiles "$out" 8 ${2:-}
python3 preview/render.py profiles "$out" sim/sample-cds.json build/preview "$car"
