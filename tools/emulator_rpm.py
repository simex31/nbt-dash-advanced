# SPDX-License-Identifier: GPL-3.0-only
"""A made-up engine speed for the BMW NBT Emulator, on its MOST server (tools/emulator.py).

Sends what NBT HUD listens for (apps/nbt-hud/hud.hpp): a Status of the Vehicle block 05/00, function 0x0CD0
EngineSpeed2, two bytes, big endian, a quarter rpm each. That an F15 sends it is not known, so this tests the app's side
only. Runs inside the emulator's viewer, on the connection its iDrive controller uses; its files are not changed."""
import math
import select
import struct
import time
from pathlib import Path

EVERY_S = 0.1
IDLE, TOP, SWEEP_S = 750, 4000, 20   # "drive": from idle to TOP and back in SWEEP_S


def rpm_at(mode, seconds):
    """The engine speed for a mode ("drive", "off" or a number); None: send nothing."""
    if mode == "drive":
        return round(IDLE + (TOP - IDLE) * (1 - math.cos(2 * math.pi * seconds / SWEEP_S)) / 2)
    return int(mode) if mode.isdigit() and int(mode) <= 10000 else None


def payload(rpm):
    return struct.pack(">H", rpm * 4)


def install(mode_file):
    """Patches the emulator's session module, already on sys.path: its loop calls select() about every 10 ms."""
    import native_controls
    import session
    mode_file = Path(mode_file)
    started = time.monotonic()
    state = {"session": None, "next": 0.0, "mode": "off", "read": 0.0}

    class Session(session.NativeInputSession):
        def __init__(self, *args, **kwargs):
            super().__init__(*args, **kwargs)
            state["session"] = self

    class Select:
        @staticmethod
        def select(readers, writers, errors, timeout=None):
            now, current = time.monotonic(), state["session"]
            if current and current.ready and current.peripheral and now >= state["next"]:
                state["next"] = now + EVERY_S
                if now >= state["read"]:
                    state["read"] = now + 0.5
                    try:
                        state["mode"] = mode_file.read_text(encoding="ascii").strip()
                    except OSError:
                        pass   # being rewritten: keep the last one
                rpm = rpm_at(state["mode"], now - started)
                if rpm is not None and readers:
                    readers[0].sendall(native_controls.data_frame(current.peripheral.target, 0x05, 0x00, 0x0CD0,
                                                                  payload(rpm)))
            return select.select(readers, writers, errors, timeout)

    session.NativeInputSession = Session
    session.select = Select
