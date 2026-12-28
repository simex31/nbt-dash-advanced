# SPDX-License-Identifier: GPL-3.0-only
# Builds NBT Dash for the head unit with QNX SDP 6.5.0 (docs/BUILD.md): the page library libNbtDash.so with its
# description and picture and text archives, the reader nbt_dash_reader, and build/nbt-dash/payload with payload.json
# for installer/nbtdash.py. Adapted from the F10 dashboard's apps/car-f10/build.py.
#
# usage: python apps/nbt-dash/build.py [--fw local/hmi-libs]
import argparse
import io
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
OUT = ROOT / "build/nbt-dash"
NAME = "NbtDash"
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tools/build"))
sys.path.insert(0, str(ROOT / "platform/wrapper-page/panel"))
sys.path.insert(0, str(HERE / "panel"))
from PIL import Image  # noqa: E402
import qnx_toolchain as qnx  # noqa: E402
from idrive_page import build_images, build_library, build_reset, RESET_PROGRAM, write_build_id, write_symbols, LANGUAGES  # noqa: E402
from layout import Layout, RICH, app_name  # noqa: E402

READER = "nbt_dash_reader"
# HmiMain3D refuses a picture archive above 1,024,000 bytes (F10 dashboard); 9 kB margin as there
IMAGE_LIMIT = 1_015_000


def palette(frames, colours=32, rich=()):
    """each picture as the smaller of its palette form and its lossless form (about half the archive); the rich ones
    stay lossless, for a glow"""
    for image_id, frame in frames:
        if image_id in rich:
            yield image_id, frame
            continue
        small = io.BytesIO()
        picture = Image.open(io.BytesIO(frame)).convert("RGBA")
        picture.quantize(colours, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE).save(small, "PNG", optimize=True)
        yield image_id, min(small.getvalue(), frame, key=len)


def reader(stage):
    most = ROOT / "platform/most-dsi"
    binary = stage / READER
    sources = [HERE / "reader/main.cpp", HERE / "reader/most_link.cpp", most / "dsi_client.cpp", most / "most/client.cpp"]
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
    build_images(stage / f"{NAME}_ALL_Images.zip", palette(pictures, rich=RICH), IMAGE_LIMIT)
    title = app_name()
    shutil.copyfile(HERE / f"page/{NAME}.manifest", stage / f"{NAME}.manifest")
    with ZipFile(stage / f"{NAME}_ALL_Texts.zip", "w", ZIP_DEFLATED) as texts:
        for language in LANGUAGES:
            lines = "".join(line + "\n" for line in layout.texts())
            texts.writestr(language + ".txt", f"100000={language}\n1={title}\n2={title}\n" + lines)


def main():
    parser = argparse.ArgumentParser(description="Build NBT Dash for the head unit")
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
        reader(stage)
        build_reset(stage)
        page(args, stage)
        write_build_id(stage / "build-id")
        for cfg in sorted((ROOT / "profiles").glob("*.cfg")):
            shutil.copyfile(cfg, stage / cfg.name)
        # the fault descriptions the reader writes into the fault record (core/dtctext.hpp)
        shutil.copyfile(ROOT / "installer/dtc-texts.txt", stage / "dtc-texts.txt")
        (stage / "symbols.txt").replace(OUT / "symbols.txt")
        files = {p.name: {"mode": "0755" if p.name in (READER, RESET_PROGRAM) else "0644"} for p in sorted(stage.iterdir())}
        (stage / "payload.json").write_text(json.dumps({"files": files}, indent=1), encoding="ascii")
        shutil.copytree(stage, payload)
    print(f"payload: {payload} ({len(files)} files)")


if __name__ == "__main__":
    main()
