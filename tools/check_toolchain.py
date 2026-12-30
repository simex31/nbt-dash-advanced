# SPDX-License-Identifier: GPL-3.0-only
"""Checks that this PC (or the CI runner) can build NBT Dash for the head unit: the QNX SDP 6.5.0 toolchain, its
license, and the two BMW libraries in local/hmi-libs (docs/BUILD.md). Then compiles the shared core with qcc for the
head unit, so a toolchain problem shows before any head unit code exists. Changes nothing outside a temporary folder.

usage: python tools/check_toolchain.py
The toolchain is found like nbt-aacp's build: NBT_QNX650, else C:\\QNX650, else local/QNX650. Its license:
QNX_CONFIGURATION, else C:\\Program Files (x86)\\QNX Software Systems, else local/qnxconfig."""
import os
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tools" / "build"))
from elf_symbols import HMI_LIBS as LIBS, dynamic_symbols  # noqa: E402


def host_bin(sdp):
    return sdp / "host" / ("win32" if os.name == "nt" else "linux") / "x86" / "usr" / "bin"


def find_sdp():
    if os.environ.get("NBT_QNX650"):
        return Path(os.environ["NBT_QNX650"])
    for place in ([Path("C:/QNX650")] if os.name == "nt" else []):
        if shutil.which("qcc", path=str(host_bin(place))):
            return place
    return ROOT / "local" / "QNX650"


def find_configuration():
    if os.environ.get("QNX_CONFIGURATION"):
        return Path(os.environ["QNX_CONFIGURATION"])
    places = [Path("C:/Program Files (x86)/QNX Software Systems"), Path("C:/Program Files/QNX Software Systems")]
    for place in (places if os.name == "nt" else []):
        if (place / "license").is_dir():
            return place
    return ROOT / "local" / "qnxconfig"


def main():
    problems = []
    sdp = find_sdp()
    qcc = shutil.which("qcc", path=str(host_bin(sdp)))
    print(f"toolchain: {sdp} ({'qcc found' if qcc else 'no qcc'})")
    if not qcc:
        problems.append(f"no qcc in {host_bin(sdp)}")
    if qcc:   # the build also calls these (tools/build/idrive_page.py)
        for name in ("ntox86-g++", "ntox86-nm"):
            if not shutil.which(name, path=str(host_bin(sdp))):
                problems.append(f"no {name} in {host_bin(sdp)}")
    conf = find_configuration()
    print(f"license:   {conf} ({'found' if (conf / 'license').is_dir() else 'missing'})")
    if not (conf / "license").is_dir():
        problems.append(f"no license folder in {conf}")
    for name in LIBS:
        path = ROOT / "local" / "hmi-libs" / name
        ok = path.is_file() and path.read_bytes()[:4] == b"\x7fELF"
        if ok:   # the build takes its imports' providers from these
            try:
                ok = bool(dynamic_symbols(path.read_bytes())[1])
            except (ValueError, struct.error):
                ok = False
        print(f"library:   {path} ({'found' if ok else 'missing or without exports'})")
        if not ok:
            problems.append(f"{name} missing or without exports (python installer/nbtdash.py libs copies it from the head unit)")
    if qcc and (conf / "license").is_dir():
        env = dict(os.environ, QNX_HOST=str(host_bin(sdp).parents[1]), QNX_TARGET=str(sdp / "target" / "qnx6"),
                   QNX_CONFIGURATION=str(conf))
        env["PATH"] = str(host_bin(sdp)) + os.pathsep + env.get("PATH", "")
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "core.cpp"
            src.write_text("".join(f'#include "core/{h.name}"\n' for h in sorted((ROOT / "core").glob("*.hpp")))
                           + "int nbtdash_core_compiles() { return 0; }\n")
            cmd = [qcc, "-V4.4.2,gcc_ntox86_cpp", "-lang-c++", "-O1", "-Wall", "-D_QNX_SOURCE", "-Wc,-std=gnu++0x",
                   "-I" + str(ROOT), "-c", str(src), "-o", str(Path(tmp) / "core.o")]
            run = subprocess.run(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            text = run.stdout.decode(errors="replace").strip()
            print(text)
            if os.environ.get("GITHUB_ACTIONS") and run.returncode:
                # annotations are readable without the run's log
                for line in [l for l in text.splitlines() if "error" in l.lower()][:20]:
                    print("::error::" + line.replace(tmp, "").replace(str(ROOT), "")[:300])
            print(f"core with qcc (gcc 4.4.2, x86 QNX 6.5): {'ok' if run.returncode == 0 else 'FAILED'}")
            if run.returncode:
                problems.append("the core did not compile with qcc")
    for p in problems:
        print(("::error::" if os.environ.get("GITHUB_ACTIONS") else "PROBLEM: ") + p)
    print("ready to build for the head unit" if not problems else "not ready")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
