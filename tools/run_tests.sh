#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# PC tests: the reader logic against the pretend cars, then the simulator with every pretend car.
set -eu
cd "$(dirname "$0")/.."
CXX="${CXX:-g++}"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"$CXX" -std=c++11 -Wall -Wextra -Werror -I. tests/test_core.cpp -o "$out/test_core"
"$out/test_core"
"$CXX" -std=c++11 -Wall -Wextra -Werror -I. sim/sim_reader.cpp -o "$out/sim_reader"
for car in f15-30d f10-520d f30-328i f15-50i unknown; do
    "$out/sim_reader" "$car" profiles "$out" 8 > "$out/log"
    printf '%-9s %s\n' "$car" "$(tail -n 1 "$out/log")"
done
# the head-unit reader's loop against the pretend cars, then its real MOST build compiled and linked on this PC
"$CXX" -std=gnu++98 -Wall -Wextra -Werror -I. tests/test_reader_app.cpp -o "$out/test_reader_app"
"$out/test_reader_app"
for f in main most_link; do
    "$CXX" -std=gnu++98 -Wall -Wextra -Werror -I. -Iplatform/most-dsi -c apps/nbt-dash/reader/$f.cpp -o "$out/$f.o"
done
"$CXX" -std=gnu++98 -I. -Iplatform/most-dsi "$out/main.o" "$out/most_link.o" platform/most-dsi/most/client.cpp \
    platform/most-dsi/dsi_client.cpp -ldl -lpthread -o "$out/nbt_dash_reader_most"
# the MOST client's joining of segmented messages, and the reboot's frames
"$CXX" -std=gnu++98 -Wall -Wextra -Werror -I. -Iplatform/most-dsi tests/test_most_reassembler.cpp -o "$out/test_most_reassembler"
"$out/test_most_reassembler"
"$CXX" -std=gnu++98 -Wall -Wextra -Werror -I. tests/test_hsfz.cpp -o "$out/test_hsfz"
"$out/test_hsfz"
# the page: its model and view, then its whole life in the platform with iDrive stood in
"$CXX" -std=gnu++98 -Wall -Wextra -Werror -I. tests/test_page_model.cpp -o "$out/test_page_model"
"$CXX" -std=gnu++98 -Wall -Wextra -Werror -I. tests/test_fault_book.cpp -lpthread -o "$out/test_fault_book"
"$out/test_fault_book"
"$out/test_page_model"
"$CXX" -std=gnu++11 -Wall -Wextra -Werror -Wno-missing-field-initializers -I. tests/test_page_host.cpp -lpthread -o "$out/test_page_host"
PWD="$(pwd)" "$out/test_page_host" > "$out/page.log" 2>&1 || { cat "$out/page.log"; exit 1; }
tail -n 1 "$out/page.log"
# the layout: within iDrive's limits, and page/plan.hpp as committed
if python3 -c "import PIL" 2>/dev/null; then
    cp apps/nbt-dash/page/plan.hpp "$out/plan.hpp"
    python3 -B apps/nbt-dash/panel/layout.py "$out/layout" > /dev/null
    cmp -s apps/nbt-dash/page/plan.hpp "$out/plan.hpp" || { echo "page/plan.hpp is not what panel/layout.py makes"; exit 1; }
    python3 -B -c "import sys; sys.path.insert(0, 'tools/build'); import idrive_page; from pathlib import Path; idrive_page.check_description(Path(sys.argv[1]))" "$out/layout/NbtDash.xml"
else
    echo "Pillow missing: layout not checked"
fi
# nbt-hud: its logic against a pretend car and cluster, then its real MOST build compiled and linked on this PC
"$CXX" -std=gnu++98 -Wall -Wextra -Werror -I. tests/test_hud.cpp -o "$out/test_hud"
"$out/test_hud"
"$CXX" -std=gnu++98 -Wall -Wextra -Werror -I. tests/test_hud_cluster.cpp -o "$out/test_hud_cluster"
"$out/test_hud_cluster"
"$CXX" -std=gnu++98 -Wall -Wextra -Werror -I. -Iplatform/most-dsi tests/test_hud_lever.cpp -o "$out/test_hud_lever"
"$out/test_hud_lever"
"$CXX" -std=gnu++98 -Wall -Wextra -Werror -I. -Iplatform/most-dsi -c apps/nbt-hud/main.cpp -o "$out/hud_main.o"
"$CXX" -std=gnu++98 -I. -Iplatform/most-dsi "$out/hud_main.o" "$out/most_link.o" platform/most-dsi/most/client.cpp \
    platform/most-dsi/dsi_client.cpp -ldl -lpthread -o "$out/nbt_hud_most"
"$CXX" -std=gnu++11 -Wall -Wextra -Werror -fno-exceptions -fno-rtti -Wno-missing-field-initializers -I. \
    tests/test_hud_page_host.cpp -lpthread -o "$out/test_hud_page_host"
(cd "$out" && ./test_hud_page_host > hud_page.log 2>&1) || { cat "$out/hud_page.log"; exit 1; }
tail -n 1 "$out/hud_page.log"
if python3 -c "import PIL" 2>/dev/null; then
    cp apps/nbt-hud/page/plan.hpp "$out/hud_plan.hpp"
    python3 -B apps/nbt-hud/panel/layout.py "$out/hud_layout" > /dev/null
    cmp -s apps/nbt-hud/page/plan.hpp "$out/hud_plan.hpp" || { echo "nbt-hud page/plan.hpp is not what panel/layout.py makes"; exit 1; }
    python3 -B -c "import sys; sys.path.insert(0, 'tools/build'); import idrive_page; from pathlib import Path; idrive_page.check_description(Path(sys.argv[1]))" "$out/hud_layout/NbtHud.xml"
fi
python3 -B tests/test_hud_install.py > "$out/hud_install.log" 2>&1 || { cat "$out/hud_install.log"; exit 1; }
echo "nbt-hud install tests passed"
python3 -B tests/test_hud_lever_process.py > "$out/hud_lever.log" 2>&1 || { cat "$out/hud_lever.log"; exit 1; }
echo "gearbox reader process tests passed ($(grep -o "^Ran [0-9]* tests" "$out/hud_lever.log"))"
python3 -B tests/test_installer.py > "$out/installer.log" 2>&1 || { cat "$out/installer.log"; exit 1; }
python3 -B tests/test_app.py > "$out/app.log" 2>&1 || { cat "$out/app.log"; exit 1; }
python3 -B tests/test_reboot.py > "$out/reboot.log" 2>&1 || { cat "$out/reboot.log"; exit 1; }
python3 -B tests/test_release.py > "$out/release.log" 2>&1 || { cat "$out/release.log"; exit 1; }
echo "installer, window app, reboot and release tests passed"
# the two apps as they are installed side by side: names, connector ids and, when built, the payloads
python3 -B tests/test_payloads.py > "$out/payloads.log" 2>&1 || { cat "$out/payloads.log"; exit 1; }
echo "payload tests passed"
# the head-unit build's plugin check: no code before the startup guard, no unexpected library, the entry exported
python3 -B tests/test_build_checks.py > "$out/build_checks.log" 2>&1 || { cat "$out/build_checks.log"; exit 1; }
echo "build check tests passed"
# the version and notes of a release (CHANGELOG.md)
python3 -B tests/test_changelog.py > "$out/changelog.log" 2>&1 || { cat "$out/changelog.log"; exit 1; }
echo "version tests passed"
echo "all tests passed"
