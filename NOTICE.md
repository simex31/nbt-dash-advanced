# Notices

## This project

`core/`, `sim/`, `tests/`, `tools/` (except `tools/build/`), `apps/`, `installer/`, `preview/render.py`,
`profiles/` and the documentation are new code, licensed under the GNU General Public License version 3
(`GPL-3.0-only`, see [LICENSE-GPL-3.0.txt](LICENSE-GPL-3.0.txt)), with the same additional permission as the
myNBT-iD4-Apps parts below for linking with the head unit's libraries and with the PolyForm Noncommercial files.
`apps/nbt-dash/build.py` and `apps/nbt-dash/reader/most_link.cpp` are adapted from the F10 dashboard's
`apps/car-f10/build.py` and `apps/car-f10/reader/transport.cpp` (GPL-3.0-only).

`platform/idrive/reboot/nbt_reset.c` and `hsfz.h` are valinet/nbt-aacp's (`src/idrive/reboot/`, main branch,
commit f564d09), GPL-3.0-only, copyright (C) 2026 Valentin Radu, unchanged but for the one line that removed
nbt-aacp's own slot mark before the reset, which NBT Dash does not have. `installer/gateway_reset.py` is from the same
project's `installer/nbt_aa_installer.py` (main branch, commit 94fa753), unchanged but for its messages, and
`reboot()` in `installer/nbtdash.py` follows its `reboot()` and `ssh_reset()`. The OPTION pages
(`tools/build/option_pages.py`, `platform/idrive/option_pages.hpp`) follow the layout of nbt-aacp's
`src/idrive/NbtAndroidAuto.xml` and myNBT-iD4-Apps 1.3.3's `tools/build/unit_settings.py`; no code was copied.

Facts taken from other projects, with where they came from:

- the tunnel frame layout and the EGS (DA12, DA2E) and N47 DDE (44BE, 44BF, 44EF, 44F8 through F303) identifiers:
  cosminr86/f10-idrive-dashboard, `apps/car-f10/reader/metrics.hpp`, `docs/DIDS.md`, `apps/car-f10/dpf-dids.cfg`
- the N55 DME identifiers 4205 and 4201 and their scales: Kammelleon/myNBT-iD4-Apps,
  `apps/boost-and-torque/README.md`
- the `22 F150` index to SGBD pairs in `profiles/index.cfg` and the SGBD-table identifiers in the engine files other
  than the N47 DPF and N55 boost ones: inotbarnacle/iDriveDeck (`source/native/src/common/f150_table.h`,
  `dme_signal_table.h`, `egs_signal_table.h`)
- the F32 435d car reads (F150, F303, boost scale, torque, exhaust, lambda), the DDE oil and gearbox oil copy
  identifiers: CalgonDD/Custom-ID6-Apps (issue 78, `engine_family.h`, `gauge_core.c`, `gearbox_temp.h`); that
  project is under the PolyForm Strict License, so only these facts are used and none of its code
- the CDS property names: f10-idrive-dashboard and myNBT-iD4-Apps
- the layout of the SAE J1979 DPF PIDs 7A, 7C and 8B: inotbarnacle/iDriveDeck (`dpf_core.c`)
- the engine speed message in `apps/nbt-hud/` (05/00, 0x0CD0): bryanmishkin/supra-native-hud (`COMPATIBILITY.md`)
- the HUD fields, their formats and the rules for stepping aside in `apps/nbt-hud/`: the `nbt_cluster` service of
  valinet/nbt-aacp and its fork simex31/nbt-aacp
- which instrument cluster answers how, and the fields of the 6WA-extended's and the 6WB's HUD (`apps/nbt-hud/cluster.hpp`):
  valinet/nbt-aacp's `cluster_detect.hpp` and `nbt_cluster.cpp`, with the findings of the owners named there; facts only
- the gearbox identifiers DA27 and 4423 and their values (`apps/nbt-hud/lever.hpp`): NBTFoundry's nf-gauges (MPL-2.0); facts
  only, none of its code
- OBD-II `01` through the tunnel of an NBT Evo: kchan438/supralink (`docs/diagnostics/README.md`)
- the fault code request's status mask: emdzej's ediabasx-docs-sgbd and CalgonDD/Custom-ID6-Apps
- the failure modes and lessons in `docs/FINDINGS.md`: valinet/nbt-aacp, JayJay3071/nbt-android-auto,
  Kammelleon/myNBT-iD4-Apps, cosminr86/f10-idrive-dashboard, inotbarnacle/iDriveDeck and ID6_apps_prerelease,
  CalgonDD/Custom-ID6-Apps, kchan438/supralink, Sq00ky/Supra-iDrive6-Android-Auto and vandelayautollc/nbt-evo-toolkit;
  no code was taken for them
- the reader's timing and failure rules: f10-idrive-dashboard and myNBT-iD4-Apps (`platform/sport-reader/README.md`
  there)
- from Kammelleon/myNBT-iD4-Apps v1.3.0 (GPL-3.0-only): the rules that only a whole fault reply covering the asked
  statuses is "no faults" and that a head unit refusal counts for the unit asked (`apps/fault-codes`); the extra
  `profiles/index.cfg` rows (`platform/ecu-identify/variants.json`); the intake air, boost, ambient and rail
  identifiers marked as from it in the engine files (`platform/ecu-profiles/profiles.json`)
- from Kammelleon/myNBT-iD4-Apps v1.3.3 (GPL-3.0-only): the N57's and later diesels' DPF identifiers, the operating mode
  467E and the oil sensor 4517 (`platform/ecu-profiles/profiles.json`), and the rules that go with them: the sensor
  before iDrive's value, and hot exhaust carrying a regeneration on but never starting one
- `installer/dtc-texts.txt`: the engine and gearbox lines of myNBT-iD4-Apps v1.3.0's
  `apps/fault-codes/texts/dtc-texts.txt`, unchanged. Its original entries come from biofotis's fork,
  GPL-3.0-only, copyright JayJay3071 and the NBT Android Auto contributors
  (https://github.com/biofotis/nbt-android-auto/blob/5c6fd0f/NOTICE.md). The sections marked "PR #19" come from
  simex31/nbt-aacp PR #19 (branch `diag-faults`), GPL-3.0-only. The reader on the head unit uses the same file for the
  fault list in iDrive.
- the fault list's iDrive screens (a Richtext list, a combined action that passes the pressed row and opens the
  detail, a wide detail state with no parent) and the framework's list table layout in
  `platform/idrive/data_table.hpp`: from Kammelleon/myNBT-iD4-Apps v1.3 (`apps/fault-codes/page/page_layout.py`,
  `platform/idrive/data_table.hpp`, GPL-3.0-only); `platform/idrive/data_table.hpp` here is that file with new comments

## The head-unit build: parts of other projects

Based on myNBT-iD4-Apps by Kamil Bugla (Kammelleon), https://github.com/Kammelleon

`platform/idrive/`, `platform/wrapper-page/`, `platform/picture/`, `platform/wrapper-reader/wrapper-reader.h` and
`tools/build/` are copied from cosminr86/f10-idrive-dashboard at commit aa177ec, which took them from
myNBT-iD4-Apps. They are licensed under the GNU General Public License version 3 (`GPL-3.0-only`).

Copyright (C) 2026 Kamil Bugla (Kammelleon, <https://github.com/Kammelleon>)

Copyright (C) 2026 the F10 iDrive Dashboard contributors (`Screen::press()` in `platform/wrapper-page/`, the image
archive limit in `tools/build/idrive_page.py`)

These files were modified by NBT Dash in December 2026. Among the changes, `platform/idrive/startup_guard.hpp` takes
two more USB kill files (`usb2`, `usb3`), so the page honours both `disable_nbtdash.txt` and nbt-aacp's `disable_aacp.txt`.

The terms of those parts, as myNBT-iD4-Apps states them:

They are licensed under the GNU General Public License version 3 (see [LICENSE-GPL-3.0.txt](LICENSE-GPL-3.0.txt),
`SPDX-License-Identifier: GPL-3.0-only`) with the two terms below.

    This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
    License as published by the Free Software Foundation, version 3.

    This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
    warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
    details.

Author attribution (GNU GPL version 3 section 7(b)): any conveyed copy of these files or of a work based on them, in
source or object form, must preserve this attribution in the documentation that comes with the work (such as its
README or NOTICE file) and in the Appropriate Legal Notices that the work displays, if it displays any:

    Based on myNBT-iD4-Apps by Kamil Bugla (Kammelleon), https://github.com/Kammelleon

Additional permission under GNU GPL version 3 section 7: If you modify this program, or any covered work, by linking
or combining it with (a) the files of this repository that are under the PolyForm Noncommercial License 1.0.0, or
(b) the libraries of the BMW NBT head unit (its operating system, its HMI framework and its multimedia and window
libraries, and the libraries they use), containing parts covered by the terms of their own licenses, the licensors of
this program grant you additional permission to convey the resulting work. Corresponding Source for a non-source form
of such a combination shall not include the source code for the parts of the head unit's libraries. The parts under
the PolyForm Noncommercial License keep that license, so a work that contains them may only be used and conveyed for
noncommercial purposes.

### NBT-AAD

`platform/most-dsi/` (the MOST and DSI client) is taken from or based on NBT-AAD by nanaisu,
<https://github.com/Sq00ky/Supra-iDrive6-Android-Auto>, licensed under the
[PolyForm Noncommercial License 1.0.0](LICENSE-PolyForm-Noncommercial-1.0.0.md), and was reworked by Valentin Radu and
JayJay3071 under the same license; this copy is the F10 dashboard's at aa177ec. The reader `nbt_dash_reader` is built
with it, so the reader, and a build of the app as a whole, may only be used for **noncommercial** purposes.

Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)

## Also credited

ghreyy59, <https://github.com/ghreyy59>, for the nbt-aacp fork.

`docs/EMULATOR.md` and `tools/emulator.py` use DAviS0d's BMW-NBT-Emulator (<https://github.com/DAviS0d/BMW-NBT-Emulator>,
PolyForm Strict License). None of it is included here.

## Saira Condensed

`preview/fonts/` and `platform/wrapper-page/panel/fonts/` hold Saira Condensed Bold and Medium by The
Saira Project Authors under the SIL Open Font License 1.1
([preview/fonts/OFL.txt](preview/fonts/OFL.txt)). Saira is a reserved font name. The head unit page's pictures are
drawn with it.

## Trademarks

BMW and iDrive are trademarks of BMW AG. This project is not affiliated with or endorsed by BMW AG.
