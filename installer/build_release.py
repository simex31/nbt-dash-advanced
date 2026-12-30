# SPDX-License-Identifier: GPL-3.0-only
"""Packs a release: the installer with the head unit builds of both apps inside (docs/BUILD.md).

usage: python installer/build_release.py --version 0.1.0 [--build 2026-12-28-1a2b3c4] [--dash DIR] [--hud DIR] [--no-exe]

Needs both payloads (by default build/nbt-dash/payload and build/nbt-hud/payload). Makes in build/release/:
  NBT-Dash-Installer-<version>.exe          one file for Windows, with Python and paramiko inside (PyInstaller; only
                                            on Windows: pip install -r installer/requirements.txt "pyinstaller>=6,<7")
  NBT-Dash-Installer-<version>-python.zip   the same for macOS, Linux or the terminal; needs Python 3
  NOTICE.md, LICENSE-*                      the notices and licences the parts of other projects require
  SHA256SUMS.txt
--build, a release's date and commit, comes after the version in the file names only.
The .exe is then started twice, without a head unit: to check what is inside it, and to open its window once.
"""
import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
OUT = ROOT / "build" / "release"
sys.dont_write_bytecode = True
sys.path.insert(0, str(HERE))
import nbtdash  # noqa: E402

PROGRAM = ("nbtdash.py", "nbtdash_app.py", "faulttexts.py", "gateway_reset.py", "dtc-texts.txt", "requirements.txt", "start-windows.cmd",
           "start-macos.command")
NOTICES = ("NOTICE.md", "LICENSE-GPL-3.0.txt", "LICENSE-PolyForm-Noncommercial-1.0.0.md")


def make_stage(stage, version, builds):
    """the folder both downloads are made from: the installer, version.txt, and payload/<app>/"""
    for name in PROGRAM:
        shutil.copyfile(HERE / name, stage / name)
    # a checkout on Windows can turn its line ends into CRLF, which sh on a Mac refuses
    script = stage / "start-macos.command"
    script.write_bytes(script.read_bytes().replace(b"\r\n", b"\n"))
    for name in (*NOTICES, "README.md"):
        shutil.copyfile(ROOT / name, stage / name)
    (stage / "version.txt").write_text(version + "\n", encoding="ascii")
    for app, folder in builds.items():
        files = nbtdash.load_payload(folder)   # stops when a listed file is missing
        library = f"lib{nbtdash.APPS[app].folder}.so"
        if library not in files:
            raise nbtdash.Stop(f"{folder} is not a build of {app}: it has no {library}")
        target = stage / "payload" / app
        target.mkdir(parents=True)
        for name in [*files, "payload.json"]:
            shutil.copyfile(Path(folder) / name, target / name)


def make_zip(stage, target):
    top = target.stem
    with ZipFile(target, "w", ZIP_DEFLATED) as z:
        for path in sorted(p for p in stage.rglob("*") if p.is_file()):
            info = ZipInfo.from_file(path, f"{top}/{path.relative_to(stage).as_posix()}")
            info.compress_type = ZIP_DEFLATED
            info.create_system = 3   # Unix, so macOS and Linux take the mode below
            info.external_attr = (0o100755 if path.suffix == ".command" else 0o100644) << 16
            z.writestr(info, path.read_bytes())


def make_exe(stage, target, work):
    data = []
    for name in ("payload", "version.txt", "dtc-texts.txt", *NOTICES):
        source = stage / name
        data += ["--add-data", f"{source}{os.pathsep}{name if source.is_dir() else '.'}"]
    subprocess.run([sys.executable, "-m", "PyInstaller", "--noconfirm", "--clean", "--onefile", "--windowed",
                    "--name", target.stem, *data, "--hidden-import", "paramiko", "--distpath", str(target.parent),
                    "--workpath", str(work / "work"), "--specpath", str(work), str(stage / "nbtdash_app.py")],
                   check=True)


def check_exe(exe, version, work):
    report = work / "self-check.txt"
    code = subprocess.run([str(exe), "--self-check", str(report)], timeout=180).returncode
    text = report.read_text(encoding="utf-8") if report.is_file() else "no report"
    print(text)
    if code or f"version {version}\n" not in text:
        raise nbtdash.Stop(f"{exe.name} does not pass its own check (exit {code})")
    subprocess.run([str(exe)], env={**os.environ, "NBTDASH_SMOKE": "1"}, timeout=180, check=True)
    print("its window opened and closed")


def main(argv=None):
    parser = argparse.ArgumentParser(description="Pack the installer with both builds inside")
    parser.add_argument("--version", required=True)
    parser.add_argument("--build", default="", help="date and commit, for the file names")
    parser.add_argument("--dash", type=Path, default=ROOT / "build/nbt-dash/payload")
    parser.add_argument("--hud", type=Path, default=ROOT / "build/nbt-hud/payload")
    parser.add_argument("--no-exe", action="store_true", help="only the Python zip")
    args = parser.parse_args(argv)
    if not re.fullmatch(r"[0-9A-Za-z][0-9A-Za-z.+-]{0,39}", args.version):
        parser.error("--version: letters, digits, dots, + and - only")
    if not re.fullmatch(r"[0-9A-Za-z-]{0,40}", args.build):
        parser.error("--build: letters, digits and - only")
    if os.name != "nt" and not args.no_exe:
        parser.error("the .exe can only be made on Windows: add --no-exe")
    if OUT.exists():
        shutil.rmtree(OUT)
    OUT.mkdir(parents=True)
    name = f"NBT-Dash-Installer-{args.version}" + (f"-{args.build}" if args.build else "")
    try:
        with tempfile.TemporaryDirectory() as temp:
            work = Path(temp)
            stage = work / "stage"
            stage.mkdir()
            make_stage(stage, args.version, {"nbt-dash": args.dash, "nbt-hud": args.hud})
            make_zip(stage, OUT / f"{name}-python.zip")
            if not args.no_exe:
                # not with_suffix(): the version has dots of its own
                make_exe(stage, OUT / f"{name}.exe", work)
                check_exe(OUT / f"{name}.exe", args.version, work)
    except nbtdash.Stop as e:
        print(f"STOPPED: {e}", file=sys.stderr)
        return 1
    for notice in NOTICES:
        shutil.copyfile(ROOT / notice, OUT / notice)
    files = sorted(p for p in OUT.iterdir())
    sums = "".join(f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n" for p in files)
    (OUT / "SHA256SUMS.txt").write_bytes(sums.encode("ascii"))
    for p in files:
        print(f"{p.name}: {p.stat().st_size:,} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
