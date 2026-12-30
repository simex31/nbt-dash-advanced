# SPDX-License-Identifier: GPL-3.0-only
"""Run NBT Dash and NBT HUD in the BMW NBT Emulator (github.com/DAviS0d/BMW-NBT-Emulator): the original NBT firmware in QEMU.

usage: python tools/emulator.py start [--car f15-30d] [--headless] [--software] [--run PROGRAM ...]
       python tools/emulator.py press menu down select ...   (also: wait2 = 2 s pause)
       python tools/emulator.py rpm drive | off | 2500
       python tools/emulator.py shot screen.png
       python tools/emulator.py log
       python tools/emulator.py stop

start puts build/nbt-dash/payload and, when it is built, build/nbt-hud/payload (each app's build.py) into a copy of the
emulator's boot image and starts it. NBT HUD's service is the real one, on the emulator's MOST server: the engine
speed there is made up (tools/emulator_rpm.py) and no HUD answers. For NBT Dash the
emulator has no disk, no SSH and no car, so the installer cannot be used and nothing answers the tunnel: the reader in
the image is the same source built with NBTDASH_HOST_LINK, against a pretend car of sim/fake_car.hpp. So this tests the
page, the reader's loop and the files between them, never the MOST link or a real control unit.

The emulator's folder is not changed except for its own caches and run logs. The image holds BMW's firmware: it stays
in local/ (ignored by git); never publish it. See docs/EMULATOR.md."""
import argparse
import ctypes
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
APPS = {"nbt-dash": "NbtDash", "nbt-hud": "NbtHud"}   # build folder -> install folder; the first is required
WORK = ROOT / "local/emulator"
IMAGE = WORK / "nbt-dash.ifs"
RPM = WORK / "rpm.txt"                 # what tools/emulator_rpm.py sends
AACP = ROOT.parent / "nbt-aacp"
RUNNER = "work/graphics-port/hmi-runner"
NATIVE_IFS = "work/bridge-v2/ifs/walthread_keyboard_dma_v2_native.ifs"
ANCHOR = b"echo HMI_ORIGINAL_RUN_TEST;"   # in the startup-script record that starts HmiMain3D
CARS = ("f15-30d", "f10-520d", "f30-328i", "f15-50i", "unknown")
READER = "nbt_dash_reader"
STAGE = "/boot/nbtdash"
PLUGINS = "/var/opt/hmi/data/rw/Plugins"
DSI = "libsys_dsi_colibry.so.3"   # in the car in /opt/sys/lib, in the emulator's image in /boot/lib

# Run by the image's startup script right before HmiMain3D. A script of its own: the boot command has a length limit
# (nbt-aacp's docs/DEVELOPMENT.md). HmiMain3D keeps the CPU busy at priority 12, so what must run beside it gets 13.
INSTALL = """\
echo NBTDASH_INSTALL
/boot/bin/mkdir -p /fs/sda1/ram3
/boot/bin/ln -sP /fs/sda1/ram3 /fs/ram3
/boot/bin/ln -sP /boot/lib/{dsi} /opt/sys/lib/{dsi}
{apps}{hmi_start}
{extra}/boot/bin/on -p 13 /boot/bin/sh {stage}/logs.sh &
"""
# a QNX program run before iDrive, such as a test: its output and exit code in the serial log
RUN = """\
/boot/bin/ln -sP /fs/sda1/ram3 /tmp
echo NBTDASH_RUN {name}
{program}
echo NBTDASH_RUN {name} exit $?
"""
# for pictures of states the emulator cannot reach (no cluster, no phone): the service is ended and its status written here
STAGED_HUD = """\
/boot/bin/on -p 13 /boot/bin/sh -c 'while [ ! -f /fs/ram3/nbthud-status ]; do /boot/bin/sleep 1; done; \
echo x > /fs/ram3/nbthud-stop; /boot/bin/sleep 3; n=0; while :; do n=$((n+1)); \
echo "code={code} state=staged up_s=$n" > /fs/ram3/nbthud-status; /boot/bin/sleep 2; done' &
"""
# what the installer would write, for OPTION > About: the last release tag, and what came after it
def version():
    done = subprocess.run(["git", "describe", "--tags", "--match", "v[0-9]*"], cwd=ROOT, capture_output=True, text=True)
    return (done.stdout.strip().lstrip("v") or "development") + " emulator"


INSTALL_APP = """\
/boot/bin/mkdir -p {home}
/boot/bin/cp {files} {home}/
echo 1 > {home}/armed
"""
# /fs/ram3 cannot be read from the PC: its logs and records go to the serial log now and then
LOGS = """\
while :; do
/boot/bin/sleep 10
echo NBTDASH_LOG_BEGIN
/boot/bin/ls -l {plugins}/* /fs/ram3/
for f in nbtdash-page.log nbtdash-reader.log nbtdash-reader.out nbtdash-car nbtdash-values nbtdash-faults \
nbthud-page.log nbthud.log nbthud-nav.log nbthud.out nbthud-status; do
if [ -f /fs/ram3/$f ]; then echo "== $f"; /boot/bin/cat /fs/ram3/$f; echo; fi
done
echo NBTDASH_LOG_END
done
"""

# The emulator's viewer on our image. Its own check for acceleration asks whether some hypervisor runs; accelerated()
# asks for the interface QEMU uses. Its coding step is left out: it needs the emulator's Zig compiler (177 MB, Git LFS)
# and another copy of the image; the image has a coding built in.
VIEWER = """
import sys
from pathlib import Path
runner, image, accelerated, headless, tools, rpm = sys.argv[1:7]
sys.path[0:0] = [runner, str(Path(runner).parent / "native-controls"), tools]
import run_hmi, viewer, emulator_rpm
emulator_rpm.install(rpm)
run_hmi.hypervisor_available = lambda: accelerated == "1"
viewer.NATIVE_IFS = Path(image)
viewer.LiveViewer._coded_ifs = lambda self: self.source_ifs
if headless == "1":
    init = viewer.LiveViewer.__init__
    def hidden(self, *args, **kwargs):
        init(self, *args, **kwargs)
        self.root.withdraw()
    viewer.LiveViewer.__init__ = hidden
sys.argv = [viewer.__file__, "--native"]
viewer.main()
"""


def accelerated():
    """True when QEMU can use the Windows Hypervisor Platform (WHvCapabilityCodeHypervisorPresent)."""
    try:
        present, written = ctypes.c_uint32(), ctypes.c_uint32()
        result = ctypes.WinDLL("WinHvPlatform.dll").WHvGetCapability(0, ctypes.byref(present), 4, ctypes.byref(written))
        return result == 0 and bool(present.value)
    except OSError:
        return False


def emulator_folder(given):
    folder = Path(given or os.environ.get("NBT_EMULATOR") or AACP / "modules/BMW-NBT-Emulator").resolve()
    image = folder / NATIVE_IFS
    if not (folder / RUNNER / "viewer.py").is_file() or not image.is_file():
        raise SystemExit(f"No BMW NBT Emulator in {folder} (docs/EMULATOR.md)")
    if image.stat().st_size < 1024 * 1024:
        raise SystemExit(f"{image} is only a Git LFS pointer: fetch it as in docs/EMULATOR.md")
    return folder


def webui(emulator):
    sys.path.insert(0, str(emulator / RUNNER))
    import webui as module
    return module


def newest_run(emulator):
    runs = sorted((emulator / RUNNER / "runs").glob("run-*"))
    if not runs:
        raise SystemExit("The emulator has not run yet")
    return runs[-1]


def build_reader(car):
    """The head unit's reader against a pretend car. The page gives it a fixed environment, so the car is set here."""
    sys.path.insert(0, str(ROOT / "tools/build"))
    import qnx_toolchain as qnx
    qnx.use_toolchain()
    source, binary = WORK / "reader.cpp", WORK / READER
    source.write_text("#include <stdlib.h>\n"
                      f'static const int pretend_car = setenv("NBTDASH_FAKE_CAR", "{car}", 0);\n'
                      '#include "apps/nbt-dash/reader/main.cpp"\n', encoding="ascii")
    subprocess.run([qnx.tool("qcc"), *qnx.CXX_FLAGS, "-DNBTDASH_HOST_LINK", "-I" + ROOT.as_posix(), source.as_posix(),
                    "-o", binary.as_posix(), "-lm"], cwd=WORK, check=True)
    return binary, qnx


def build_hmi_start(qnx):
    """nbt-aacp's helper that gives iDrive's start the CPU a spinning thread takes from it in the emulator, waiting for
    this app's start mark instead of nbt-aacp's. Optional: without it the page is created about a minute later."""
    source = AACP / "scripts/emulator/hmi_start.c"
    if not source.is_file():
        print(f"{source} not found: the apps appear about 90 s after iDrive starts, not 10 s")
        return None
    # its DONE is the file it waits for, whatever nbt-aacp calls it
    text, found = re.subn(r'^(#define DONE )"[^"\n]*"', r'\1"/fs/ram3/nbtdash-loaded"',
                          source.read_text(encoding="utf-8"), flags=re.MULTILINE)
    if found != 1:
        print(f"{source} has changed (no single #define DONE): the apps appear about 90 s after iDrive starts, not 10 s")
        return None
    copy, binary = WORK / "hmi_start.c", WORK / "nbt_hmi_start"
    copy.write_text(text, encoding="utf-8")
    subprocess.run([qnx.tool("qcc"), *qnx.C_FLAGS, "-O2", "-Wc,-std=gnu99", "-D_QNX_SOURCE", copy.as_posix(), "-o",
                    binary.as_posix()], cwd=WORK, check=True)
    return binary


def patch_startup(data):
    """The startup script with our install in front of HmiMain3D's start (its one record with ANCHOR)."""
    result, offset, patched = bytearray(), 0, 0
    while offset + 4 <= len(data):
        size = struct.unpack_from("<H", data, offset)[0]
        if not size:
            break
        if size < 4 or offset + size > len(data):
            raise SystemExit("Invalid record in the image's startup script")
        record = bytearray(data[offset:offset + size])
        if ANCHOR in record:
            record = record.replace(ANCHOR, f"/boot/bin/sh {STAGE}/install.sh; ".encode() + ANCHOR)
            record.extend(b"\0" * (-len(record) % 4))
            struct.pack_into("<H", record, 0, len(record))
            patched += 1
        result += record
        offset += size
    if patched != 1:
        raise SystemExit(f"Expected one HmiMain3D start in the image's startup script, found {patched}")
    return bytes(result + data[offset:])


def sha256(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def drop_old_images(emulator):
    """Our previous image and what the emulator cached for it (262 MB each); nobody else's."""
    if not IMAGE.is_file():
        return
    digest = sha256(IMAGE)
    for manifest in (emulator / RUNNER / "boot-cache").glob("*.json"):
        try:
            source = json.loads(manifest.read_text(encoding="utf-8"))["identity"]["source"]
        except (OSError, ValueError, KeyError, TypeError):
            continue
        if source == digest:
            manifest.with_suffix(".elf").unlink(missing_ok=True)
            manifest.unlink()
    IMAGE.unlink()


def build_image(emulator, car, programs=(), hud_code=None):
    apps = {}
    for app in APPS:
        listing = ROOT / "build" / app / "payload/payload.json"
        if listing.is_file():
            apps[app] = sorted(json.loads(listing.read_text(encoding="ascii"))["files"])
        else:
            print(f"{app} is not built: python apps/{app}/build.py")
    if "nbt-dash" not in apps:
        raise SystemExit("NBT Dash is needed")
    WORK.mkdir(parents=True, exist_ok=True)
    reader, qnx = build_reader(car)
    hmi_start = build_hmi_start(qnx)
    add = {f"{STAGE}/{app}/{name}": reader if name == READER else ROOT / "build" / app / "payload" / name
           for app, names in apps.items() for name in names}
    # the C++ runtime the reader needs: the car has it, the emulator's image does not
    add["/boot/lib/libcpp.so.4"] = qnx.sdp_root() / "target/qnx6/x86/lib/libcpp.so.4"
    if hmi_start:
        add[f"{STAGE}/nbt_hmi_start"] = hmi_start
    (WORK / "version").write_text(version() + "\n", encoding="ascii", newline="\n")
    for app, names in apps.items():
        names.append("version")
        add[f"{STAGE}/{app}/version"] = WORK / "version"
    for program in programs:
        add[f"{STAGE}/run/{Path(program).name}"] = Path(program)
    extra = "".join(RUN.format(program=f"{STAGE}/run/{Path(p).name}", name=Path(p).name) for p in programs)
    if hud_code is not None:
        extra += STAGED_HUD.format(code=hud_code)
    scripts = {"install.sh": INSTALL.format(stage=STAGE, dsi=DSI, apps="".join(
                   INSTALL_APP.format(home=f"{PLUGINS}/{APPS[app]}", files=" ".join(f"{STAGE}/{app}/{n}" for n in names))
                   for app, names in apps.items()), extra=extra,
                                            hmi_start=f"/boot/bin/on -p 30 {STAGE}/nbt_hmi_start &" if hmi_start else ""),
               "logs.sh": LOGS.format(plugins=PLUGINS)}
    for name, text in scripts.items():
        (WORK / name).write_text(text, encoding="ascii", newline="\n")
        add[f"{STAGE}/{name}"] = WORK / name
    sys.path.insert(0, str(emulator / "tools"))
    from inspect_nbt_ifs import find_imagefs
    from repack_nbt_ifs import repack
    source = emulator / NATIVE_IFS
    data = source.read_bytes()
    entries = {e["path"]: e for e in find_imagefs(data)["entries"]}
    script = entries["proc/boot/.startupscript"]
    startup = WORK / "startupscript.bin"
    startup.write_bytes(patch_startup(data[script["absolute_offset"]:script["absolute_offset"] + script["size"]]))
    drop_old_images(emulator)
    repack(source, IMAGE, {"proc/boot/.startupscript": startup},
           {inside.lstrip("/"): path for inside, path in add.items() if inside.lstrip("/") not in entries}, add_mode=0o755)
    return IMAGE


def start(emulator, args):
    if webui(emulator).current()[0]:
        raise SystemExit("The emulator is running: python tools/emulator.py stop")
    if shutil.disk_usage(ROOT).free < 3 * 1024 ** 3:
        raise SystemExit("Less than 3 GB free: an image and its caches take about 1 GB")
    image = build_image(emulator, args.car, args.run, args.hud_code)
    set_rpm(args.rpm)
    fast = accelerated() and not args.software
    pythonw = Path(sys.executable).with_name("pythonw.exe")
    subprocess.Popen([str(pythonw if pythonw.is_file() else sys.executable), "-c", VIEWER, str(emulator / RUNNER),
                      str(image), "1" if fast else "0", "1" if args.headless else "0",
                      str(Path(__file__).resolve().parent), str(RPM)], cwd=emulator,
                     stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                     creationflags=subprocess.CREATE_NO_WINDOW)
    print(f"image: {image} ({image.stat().st_size / 1e6:.0f} MB), pretend car {args.car}")
    print("CPU: " + ("Windows Hypervisor Platform" if fast else
                     "software (slow)"))


def set_rpm(mode):
    from emulator_rpm import rpm_at
    if mode != "off" and rpm_at(mode, 0) is None:
        raise SystemExit("rpm: drive (idle to 4000 and back), off, or a number up to 10000")
    RPM.write_text(mode + "\n", encoding="ascii")


def press(emulator, keys):
    ui = webui(emulator)
    for key in keys:
        if key.startswith("wait"):
            time.sleep(float(key[4:] or 1))
            continue
        try:
            ui.action(key)
        except ValueError as error:
            raise SystemExit(f"{key}: {error}")
        time.sleep(0.5)


def shot(emulator, path):
    png = webui(emulator).png_frame()
    if not png:
        raise SystemExit("No picture: the emulator is not running or has not drawn yet")
    Path(path).write_bytes(png)


def log(emulator):
    """The last copy of the app's logs in the serial log, or its last lines before there is one."""
    text = (newest_run(emulator) / "serial_com1.log").read_text(encoding="utf-8", errors="replace")
    body, end, _ = text.rpartition("NBTDASH_LOG_END")
    print(body.rpartition("NBTDASH_LOG_BEGIN")[2].strip() if end else text[-4000:])


def stop(emulator):
    ui = webui(emulator)
    run, info = ui.current()
    if not run:
        print("The emulator is not running")
        return
    with (run / "controller-actions.jsonl").open("a", encoding="utf-8") as actions:
        actions.write('{"action": "stop"}\n')
    pids = [info.get("qemu_pid"), info.get("owner_pid")]
    for _ in range(20):
        if not pids[0] or not ui.alive(pids[0]):
            break
        time.sleep(0.5)
    for pid in pids:   # the viewer's window stays after a stop
        if pid and ui.alive(pid):
            subprocess.run(["taskkill", "/F", "/T", "/PID", str(pid)], capture_output=True)
    print("stopped")


def main():
    parser = argparse.ArgumentParser(description="Run NBT Dash in the BMW NBT Emulator (docs/EMULATOR.md)")
    parser.add_argument("--emulator", help="its folder (default: NBT_EMULATOR, else nbt-aacp's submodule)")
    actions = parser.add_subparsers(dest="action", required=True)
    p = actions.add_parser("start")
    p.add_argument("--car", choices=CARS, default=CARS[0])
    p.add_argument("--headless", action="store_true", help="no window")
    p.add_argument("--software", action="store_true", help="do not use the Windows Hypervisor Platform")
    p.add_argument("--run", nargs="+", default=[], help="QNX programs to run at the start, output in the serial log")
    p.add_argument("--hud-code", type=int, help="show this state on NBT HUD's page (codes.hpp), without its service")
    p.add_argument("--rpm", default="drive", help="the made-up engine speed: drive (default), off or a number")
    actions.add_parser("rpm").add_argument("mode", help="drive, off or a number")
    actions.add_parser("press").add_argument("keys", nargs="+")
    actions.add_parser("shot").add_argument("file")
    actions.add_parser("log")
    actions.add_parser("stop")
    args = parser.parse_args()
    if os.name != "nt":
        raise SystemExit("The emulator's QEMU and renderer are Windows programs")
    emulator = emulator_folder(args.emulator)
    if args.action == "start":
        start(emulator, args)
    elif args.action == "rpm":
        set_rpm(args.mode)
    elif args.action == "press":
        press(emulator, args.keys)
    elif args.action == "shot":
        shot(emulator, args.file)
    elif args.action == "log":
        log(emulator)
    else:
        stop(emulator)


if __name__ == "__main__":
    main()
