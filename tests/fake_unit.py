# SPDX-License-Identifier: GPL-3.0-only
"""The fake head unit of the installer tests: a temporary folder and sh, also on Windows with Git's sh.

The installer takes only paths from "/", as on the head unit. On Windows the folder is named without its drive, which
Python understands while the current folder is on the same drive, and its commands name the drive as Git's sh does (/c)."""
import os
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "installer"))
import nbtdash  # noqa: E402

WINDOWS = os.name == "nt"
DRIVE, _TEMP = os.path.splitdrive(os.path.realpath(tempfile.gettempdir()))
TEMP = _TEMP.replace("\\", "/")
MOUNT = "/" + DRIVE[0].lower() if WINDOWS else ""


class Folder(tempfile.TemporaryDirectory):
    """a temporary folder whose name starts with / everywhere"""

    def __init__(self):
        self.cwd = os.getcwd()
        if WINDOWS and os.path.splitdrive(os.getcwd())[0].lower() != DRIVE.lower():
            os.chdir(DRIVE + "\\")
        super().__init__()
        if WINDOWS:
            self.name = TEMP + "/" + os.path.basename(self.name)

    def cleanup(self):
        try:
            super().cleanup()
        finally:
            os.chdir(self.cwd)


def for_sh(text):
    """a command or script for sh"""
    return text.replace(TEMP, MOUNT + TEMP) if WINDOWS else text


def from_sh(text):
    """what a script run by sh wrote"""
    return text.replace(MOUNT + TEMP, TEMP) if WINDOWS else text


class Transport(nbtdash.LocalTransport):
    def run(self, command, stdin=b"", timeout=60):
        return super().run(for_sh(command), stdin, timeout)
