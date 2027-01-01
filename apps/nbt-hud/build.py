# SPDX-License-Identifier: GPL-3.0-only
# Builds nbt-hud for the head unit with QNX SDP 6.5.0 (docs/BUILD.md, the same toolchain and local/ folder as
# NBT Dash): the page library libNbtHud.so with its description and picture and text archives, the service nbt_hud,
# and build/nbt-hud/payload with payload.json for the installer (python installer/nbtdash.py install --app nbt-hud).
#
# usage: python apps/nbt-hud/build.py [--fw local/hmi-libs]
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
OUT = ROOT / "build/nbt-hud"
NAME = "NbtHud"
SERVICE = "nbt_hud"
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tools/build"))
sys.path.insert(0, str(ROOT / "platform/wrapper-page/panel"))
sys.path.insert(0, str(HERE / "panel"))
import qnx_toolchain as qnx  # noqa: E402
from idrive_page import build_images, build_library, build_reset, RESET_PROGRAM, write_build_id, write_symbols, LANGUAGES  # noqa: E402
from layout import Layout, app_name  # noqa: E402


def service(stage):
    most = ROOT / "platform/most-dsi"
    binary = stage / SERVICE
    sources = [HERE / "main.cpp", ROOT / "apps/nbt-dash/reader/most_link.cpp", most / "dsi_client.cpp", most / "most/client.cpp"]
    command = [qnx.tool("qcc"), *qnx.CXX_FLAGS, "-I" + most.as_posix(), "-I" + ROOT.as_posix(),
               *(s.as_posix() for s in sources), "-o", binary.as_posix(), "-lm"]
    subprocess.run(command, cwd=stage, check=True)
    print(f"Built {binary.name} ({binary.stat().st_size:,} bytes)")


def page(args, stage):
    shared = ROOT / "platform/wrapper-page"
    sources = [HERE / "page/entry.cpp", *(shared / f for f in ("page.cpp", "visit.cpp", "subscriptions.cpp", "tick.cpp"))]
    library = stage / f"lib{NAME}.so"
    plan = HERE / "page/plan.hpp"
    before = plan.read_bytes()
    layout = Layout()
    pictures = list(layout.generate(stage / f"{NAME}.xml"))   # rewrites page/plan.hpp: it must not change
    if plan.read_bytes() != before:
        raise SystemExit("page/plan.hpp changed: run panel/layout.py, commit plan.hpp, and build again")
    nm, providers = build_library(args, library, sources)
    write_symbols(library, nm, providers, stage / "symbols.txt")
    build_images(stage / f"{NAME}_ALL_Images.zip", pictures)
    title = app_name()
    shutil.copyfile(HERE / f"page/{NAME}.manifest", stage / f"{NAME}.manifest")
    with ZipFile(stage / f"{NAME}_ALL_Texts.zip", "w", ZIP_DEFLATED) as texts:
        for language in LANGUAGES:
            lines = "".join(line + "\n" for line in layout.texts())
            texts.writestr(language + ".txt", f"100000={language}\n1={title}\n2={title}\n" + lines)


def main():
    parser = argparse.ArgumentParser(description="Build nbt-hud for the head unit")
    parser.add_argument("--fw", type=Path, default=ROOT / "local/hmi-libs", help="the two iDrive framework libraries")
    args = parser.parse_args()
    args.sdp = qnx.sdp_root()
    args.fw = args.fw.resolve()
    qnx.use_toolchain()
    OUT.mkdir(parents=True, exist_ok=True)
    os.environ["TMP"] = os.environ["TEMP"] = os.environ["TMPDIR"] = str(OUT)
    payload = OUT / "payload"
    if payload.exists():
        shutil.rmtree(payload)
    with tempfile.TemporaryDirectory(dir=OUT) as temp:
        stage = Path(temp)
        service(stage)
        build_reset(stage)   # the installer's Reboot head unit runs it
        page(args, stage)
        write_build_id(stage / "build-id")
        (stage / "symbols.txt").replace(OUT / "symbols.txt")
        files = {p.name: {"mode": "0755" if p.name in (SERVICE, RESET_PROGRAM) else "0644"} for p in sorted(stage.iterdir())}
        (stage / "payload.json").write_text(json.dumps({"files": files}, indent=1), encoding="ascii")
        shutil.copytree(stage, payload)
    print(f"payload: {payload} ({len(files)} files)")


if __name__ == "__main__":
    main()
