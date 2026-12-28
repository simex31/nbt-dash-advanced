# Testing in the emulator

BMW-NBT-Emulator (linked in the [credits](../README.md#credits)) runs the original NBT firmware in QEMU on Windows.
`tools/emulator.py` puts both apps into a copy of its boot image and starts it, with a simulated car behind the reader.

**It tests** that iDrive loads the pages, the menu entries, every screen, the startup guard, and the page and reader
working together. **It cannot test** the MOST link, the diagnostic tunnel, a real control unit or your car's firmware.
It gives no car data (CDS) either, so coolant stays at `--`, and engine oil too on cars without their own sensor.

## Setup

You need the toolchain and libraries of [BUILD.md](BUILD.md), Python 3 with Tk and Pillow, Git LFS and a clone of the
emulator. Its large files are about 10 GB and only one is needed, so clone it with `GIT_LFS_SKIP_SMUDGE=1` set and
fetch that one inside its folder:

```
git lfs pull --include="work/bridge-v2/ifs/walthread_keyboard_dma_v2_native.ifs"
```

Give its folder with `--emulator <folder>` or the variable `NBT_EMULATOR`.

## Run

```
python apps/nbt-dash/build.py
python apps/nbt-hud/build.py
python tools/emulator.py start --car f15-30d
```

The cars are `f15-30d`, `f10-520d`, `f30-328i`, `f15-50i` and `unknown`. In the window, up and down turn the controller,
Enter presses it, Esc is BACK and M is MENU. The apps are the last entries under Vehicle information. NBT HUD is left
out when it is not built.

From a script (`start --headless` for no window):

```
python tools/emulator.py press menu down down down down down down select
python tools/emulator.py shot screen.png
python tools/emulator.py log
python tools/emulator.py stop
```

The menus remember their last position, so check with `shot` where you are. `log` shows the apps' logs, copied out every
10 s. A run ends by itself after an hour. Every start counts as a first start, so the stability notice shows for two
minutes.

## Engine speed for NBT HUD

The emulator sends no engine speed, so `tools/emulator_rpm.py` puts a made-up one on its MOST server:

```
python tools/emulator.py rpm drive     # idle to 4000 rpm and back every 20 s
python tools/emulator.py rpm 2500
python tools/emulator.py rpm off
```

No cluster answers here, so with the HUD rpm on the page says "No answer from the HUD". `start --hud-code N` shows
another state of the page (`apps/nbt-hud/codes.hpp`) with a made-up status.

## C++ tests on QNX

`start --run <program>` runs a program built with qcc before iDrive starts. Its output is in the newest
`work/graphics-port/hmi-runner/runs/run-*/serial_com1.log` in the emulator's folder.

## Notes

- The image holds BMW's firmware. It stays in `local/emulator/`, which git ignores: never publish it.
- The emulator's licence (PolyForm Strict) allows noncommercial use but no distribution or changes. None of its code is
  copied here; the script adapts its viewer in memory.
- An image and the emulator's cache of it take about 530 MB; the next start removes the previous ones.
