# SPDX-License-Identifier: GPL-3.0-only
"""PC tests of the packed release (installer/build_release.py): the zip is made, unpacked and asked about itself.
Run from the repository root: python3 -B tests/test_release.py"""
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "installer"))
import build_release  # noqa: E402
import nbtdash  # noqa: E402
import nbtdash_app  # noqa: E402

ASK = """import sys, json; sys.path.insert(0, sys.argv[1]); import nbtdash, nbtdash_app
from pathlib import Path
nbtdash_app.SETTINGS = Path(sys.argv[2])
c = nbtdash_app.Controller(None, None, None); nbtdash_app.load_settings(c); nbtdash_app.save_settings(c)
first = c.build_text(); c.pick("nbt-dash"); second = c.build_text(); c.settings["payload"] = "/my/build"
third = c.build_text(); c.pick("nbt-hud"); c.settings["payload"] = str(nbtdash.NBT_HUD.payload)
print(json.dumps({"shown": [first, second, third], "settings": c.settings, "data": str(nbtdash.data_folder()), "version": nbtdash.version(),
                  "hud": len(nbtdash.load_payload(nbtdash.NBT_HUD.payload))}))"""


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name).resolve()
        self.addCleanup(self.tmp.cleanup)
        self.out, build_release.OUT = build_release.OUT, self.root / "out"
        self.addCleanup(setattr, build_release, "OUT", self.out)
        self.dash = self.build("dash", "libNbtDash.so")
        self.hud = self.build("hud", "libNbtHud.so")

    def build(self, name, library):
        folder = self.root / name
        folder.mkdir()
        (folder / library).write_bytes(b"\x7fELF" + os.urandom(200))
        (folder / "payload.json").write_text(json.dumps({"files": {library: {"mode": "0644"}}}))
        return folder

    def pack(self, dash=None, hud=None, version="0.1.0"):
        return build_release.main(["--version", version, "--dash", str(dash or self.dash), "--hud", str(hud or self.hud),
                                   "--no-exe"])

    def test_the_unpacked_zip_uses_its_own_builds_and_a_lasting_folder(self):
        self.assertEqual(self.pack(), 0)
        archive = self.root / "out" / "NBT-Dash-Installer-0.1.0-python.zip"
        with ZipFile(archive) as z:
            z.extractall(self.root / "unpacked")
            script = z.getinfo(archive.stem + "/start-macos.command")
            self.assertEqual(script.external_attr >> 16 & 0o777, 0o755)
            self.assertNotIn(b"\r", z.read(script))
        top = self.root / "unpacked" / archive.stem
        for name in (*build_release.NOTICES, "README.md"):
            self.assertTrue((top / name).is_file())
        # settings an earlier run or a clone left behind: their folders must not be used, the rest must
        settings = self.root / "settings.json"
        settings.write_text(json.dumps({"app": "nbt-hud", "ip": "10.0.0.1", "payload": "/old/build", "backups": "/gone"}))
        p = subprocess.run([sys.executable, "-B", "-c", ASK, str(top), str(settings)], stdout=subprocess.PIPE, check=True)
        got = json.loads(p.stdout)
        self.assertEqual(got["version"], "0.1.0")
        self.assertEqual(got["hud"], 1)
        self.assertEqual(got["shown"], ["Built in: NBT HUD 0.1.0", "Built in: NBT Dash 0.1.0", "/my/build"])
        self.assertEqual(got["settings"]["ip"], "10.0.0.1")
        self.assertEqual(Path(got["settings"]["payload"]), top / "payload" / "nbt-hud")
        self.assertEqual(Path(got["data"]), Path.home() / "NBT Dash")
        self.assertEqual(Path(got["settings"]["backups"]), Path.home() / "NBT Dash" / "backups")
        self.assertFalse({"payload", "backups"} & set(json.loads(settings.read_text())))

    def test_checksums_cover_every_file(self):
        self.pack()
        out = self.root / "out"
        listed = {line.split("  ")[1] for line in (out / "SHA256SUMS.txt").read_text().splitlines()}
        self.assertEqual(listed, {p.name for p in out.iterdir()} - {"SHA256SUMS.txt"})

    def test_swapped_or_missing_builds_are_refused(self):
        self.assertEqual(self.pack(dash=self.hud, hud=self.dash), 1)
        (self.hud / "payload.json").unlink()
        self.assertEqual(self.pack(), 1)

    def test_the_date_and_commit_are_in_the_file_names_only(self):
        args = ["--version", "0.2.0", "--dash", str(self.dash), "--hud", str(self.hud), "--no-exe", "--build"]
        self.assertEqual(build_release.main([*args, "2026-12-28-1a2b3c4"]), 0)
        with ZipFile(self.root / "out" / "NBT-Dash-Installer-0.2.0-2026-12-28-1a2b3c4-python.zip") as z:
            self.assertEqual(z.read("NBT-Dash-Installer-0.2.0-2026-12-28-1a2b3c4-python/version.txt").strip(), b"0.2.0")
        with self.assertRaises(SystemExit):
            build_release.main([*args, "../x"])

    def test_a_version_is_a_plain_name(self):
        for bad in ("../x", "a b", "", "a/b"):
            with self.assertRaises(SystemExit):
                self.pack(version=bad)

    def test_the_repository_itself_is_not_a_release(self):
        self.assertFalse(nbtdash.packaged())
        self.assertEqual(nbtdash.data_folder(), nbtdash.ROOT)
        self.assertEqual(nbtdash.version(), "development")
        report = self.root / "report.txt"
        nbtdash_app.self_check(report)
        self.assertIn("version development", report.read_text())


if __name__ == "__main__":
    unittest.main(verbosity=1)
