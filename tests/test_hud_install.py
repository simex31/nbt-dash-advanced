# SPDX-License-Identifier: GPL-3.0-only
"""PC tests of the installer for NBT HUD and for both apps side by side, against a fake head-unit file tree with sh
standing in for the head unit's shell. Run from the repository root: python3 -B tests/test_hud_install.py"""
import json
import os
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "installer"))
import fake_unit  # noqa: E402
import nbtdash  # noqa: E402
import nbtdash_app  # noqa: E402


def payload(folder, files):
    folder.mkdir(parents=True)
    for name, mode in files.items():
        (folder / name).write_bytes(os.urandom(2000))
    (folder / "payload.json").write_text(json.dumps({"files": {n: {"mode": m} for n, m in files.items()}}))
    return folder


class Both(unittest.TestCase):
    def setUp(self):
        self.tmp = fake_unit.Folder()
        self.root = self.tmp.name + "/hu"
        self.dash = nbtdash.Layout(self.root)
        self.hud = nbtdash.Layout(self.root, nbtdash.NBT_HUD)
        Path(self.dash.plugins, "CarF10").mkdir(parents=True)
        Path(self.dash.plugins, "CarF10", "libCarF10.so").write_bytes(b"another app\n")
        Path(self.dash.ram).mkdir(parents=True)
        self.backups = Path(self.tmp.name, "backups")
        self.dash_build = payload(Path(self.tmp.name, "dash"), {"libNbtDash.so": "0644", "nbt_dash_reader": "0755"})
        self.hud_build = payload(Path(self.tmp.name, "hud"), {"libNbtHud.so": "0644", "nbt_hud": "0755",
                                                              "NbtHud.xml": "0644", "NbtHud.manifest": "0644"})
        self.dash_car = nbtdash.Car(fake_unit.Transport(), self.dash)
        self.hud_car = nbtdash.Car(fake_unit.Transport(), self.hud)

    def tearDown(self):
        self.tmp.cleanup()

    def act(self, action, car, build=None):
        return nbtdash.perform(action, car, build, self.backups, assume=True, need_qnx=False)

    def tree(self, folder):
        return {p.name: p.read_bytes() for p in Path(folder).iterdir()} if Path(folder).exists() else {}

    def test_hud_installs_in_its_own_folder(self):
        self.act("install", self.hud_car, self.hud_build)
        home = Path(self.hud.home)
        self.assertEqual(home.name, "NbtHud")
        self.assertTrue((home / "armed").exists() and (home / "nbt_hud").exists())
        if not fake_unit.WINDOWS:                             # which has no such mode
            self.assertEqual(oct((home / "nbt_hud").stat().st_mode & 0o777), "0o755")
        self.assertFalse((home / "draw").exists())           # it starts listening only
        self.assertFalse(Path(self.dash.home).exists())       # NBT Dash is not touched
        self.assertEqual(self.act("status", self.hud_car), "active")
        self.assertEqual(self.act("status", self.dash_car), "absent")

    def test_both_side_by_side_and_each_on_its_own(self):
        self.act("install", self.dash_car, self.dash_build)
        dash_before = self.tree(self.dash.home)
        self.act("install", self.hud_car, self.hud_build)
        self.assertEqual(self.tree(self.dash.home), dash_before)    # NBT HUD's install leaves NBT Dash byte for byte
        self.act("disable", self.hud_car)
        self.assertEqual(self.act("status", self.hud_car), "disabled")
        self.assertEqual(self.act("status", self.dash_car), "active")
        self.act("enable", self.hud_car)
        # uninstall NBT HUD, two steps (iDrive keeps the loaded library open): NBT Dash stays
        Path(self.hud.loaded).write_text("1")
        self.assertEqual(self.act("uninstall", self.hud_car), "pending")
        Path(self.hud.loaded).unlink()
        self.assertEqual(self.act("uninstall", self.hud_car), "removed")
        self.assertFalse(Path(self.hud.home).exists())
        self.assertEqual(self.tree(self.dash.home), dash_before)
        self.assertEqual(self.act("status", self.dash_car), "active")

    def test_hud_switch_and_reinstall_keeps_it(self):
        self.act("install", self.hud_car, self.hud_build)
        self.assertEqual(self.act("hud-on", self.hud_car), "hud-on")
        self.assertEqual(Path(self.hud.home, "draw").read_bytes(), b"1\n")
        self.act("install", self.hud_car, self.hud_build)           # an update keeps the switch as it was
        self.assertTrue(Path(self.hud.home, "draw").exists())
        Path(self.hud.home, "bar-ack").write_text("1\n")              # HUD settings > Config: kept too
        Path(self.hud.home, "bar-rpm").write_text("6000\n")
        self.assertFalse(Path(self.hud.home, "lever").exists())       # D, S or M: off after an install, kept once ticked
        Path(self.hud.home, "lever").write_text("1\n")
        Path(self.hud.home, "cluster").write_text("6wa-full area15\n")  # which cluster the car has does not change with an update
        self.act("install", self.hud_car, self.hud_build)
        self.assertTrue(Path(self.hud.home, "bar-ack").exists())
        self.assertTrue(Path(self.hud.home, "lever").exists())
        self.assertEqual(Path(self.hud.home, "cluster").read_text(), "6wa-full area15\n")
        self.assertEqual(Path(self.hud.home, "bar-rpm").read_text(), "6000\n")
        self.act("hud-off", self.hud_car)
        self.assertFalse(Path(self.hud.home, "draw").exists())
        # a new build proves its drawing again: the draw guard's marks go on install, the switch stays
        self.act("hud-on", self.hud_car)
        Path(self.hud.home, "draw-proven").write_text("1\n")
        Path(self.hud.home, "draw-attempt.tmp").write_text("1\n")
        Path(self.hud.home, "sport-proven").write_text("1\n")         # each layout's too
        Path(self.hud.home, "sport-attempt").write_text("1\n")
        self.act("install", self.hud_car, self.hud_build)
        self.assertTrue(Path(self.hud.home, "draw").exists())
        self.assertFalse(Path(self.hud.home, "draw-proven").exists() or Path(self.hud.home, "draw-attempt.tmp").exists())
        self.assertFalse(Path(self.hud.home, "sport-proven").exists() or Path(self.hud.home, "sport-attempt").exists())
        # the switch, an options file and the draw guard's marks are the app's own: uninstall removes them
        Path(self.hud.home, "draw-attempt").write_text("1\n")
        Path(self.hud.home, "sport-attempt").write_text("1\n")
        Path(self.hud.home, "options").write_text("--get-rpm\n")
        Path(self.hud.home, "gear").write_text("B\n")
        Path(self.hud.home, "bar-4000").write_text("1\n")
        Path(self.hud.home, "cluster.tmp").write_text("6wa")
        Path(self.hud.home, "bar-rpm.tmp").write_text("6")            # the power went while a choice was written
        self.assertEqual(self.act("uninstall", self.hud_car), "removed")
        self.assertFalse(Path(self.hud.home).exists())

    def test_update_from_before_the_clusters_were_asked(self):
        home = Path(self.hud.home)
        self.act("install", self.hud_car, self.hud_build)
        self.assertFalse((home / "drawn-before").exists())            # a fresh install knows nothing of this car
        (home / "draw-attempt").write_text("1\n")                     # an older version that never proved itself
        self.act("install", self.hud_car, self.hud_build)
        self.assertFalse((home / "drawn-before").exists())
        (home / "draw-proven").write_text("1\n")                      # 0.7.3 had drawn here
        self.act("install", self.hud_car, self.hud_build)
        self.assertTrue((home / "drawn-before").exists())
        self.assertFalse((home / "draw-proven").exists())             # the new build proves itself all the same
        self.act("install", self.hud_car, self.hud_build)             # and once more before the cluster answered
        self.assertTrue((home / "drawn-before").exists())
        (home / "drawn-before").unlink()                              # the service, once it knows the cluster
        (home / "cluster").write_text("6wb\n")
        (home / "draw-proven").write_text("1\n")
        self.act("install", self.hud_car, self.hud_build)
        self.assertFalse((home / "drawn-before").exists())
        self.act("uninstall", self.hud_car)
        self.assertFalse(home.exists())

    def test_actions_of_the_other_app_are_refused(self):
        with self.assertRaises(nbtdash.Stop):
            self.act("hud-on", self.dash_car)
        for action in ("probe", "faults", "libs"):
            with self.assertRaises(nbtdash.Stop):
                self.act(action, self.hud_car, self.hud_build)
        with self.assertRaises(nbtdash.Stop):                        # not installed yet
            self.act("hud-on", self.hud_car)

    def test_hud_writes_only_in_its_folder(self):
        with self.assertRaises(nbtdash.Stop):
            self.hud_car.write("x", b"1", folder=self.dash.home)

    def test_layouts(self):
        self.assertEqual(self.dash.home, self.root + "/var/opt/hmi/data/rw/Plugins/NbtDash")   # as before
        self.assertEqual(self.dash.loaded, self.root + "/fs/ram3/nbtdash-loaded")
        self.assertEqual([p for _, p in self.dash.logs], [self.root + "/fs/ram3/nbtdash-" + n
                                                          for n in ("page.log", "reader.log", "reader.out")])
        self.assertEqual(self.hud.loaded, self.root + "/fs/ram3/nbthud-loaded")
        self.assertIn(("Service log", self.root + "/fs/ram3/nbthud.log"), self.hud.logs)
        self.assertEqual(str(nbtdash.NBT_HUD.payload), str(nbtdash.ROOT / "build" / "nbt-hud" / "payload"))

    def test_window_app_picks_the_app(self):
        lines, results = [], []
        made = []

        def make(settings, password):
            made.append(settings["app"])
            return nbtdash.Car(fake_unit.Transport(), nbtdash.Layout(self.root, nbtdash.APPS[settings["app"]]))
        c = nbtdash_app.Controller(lines.append, lambda q: True, lambda *r: results.append(r), make_car=make)
        self.assertEqual(c.app().key, "nbt-dash")                      # NBT Dash by default, as before
        c.pick("nbt-hud")
        self.assertEqual(c.settings["payload"], str(nbtdash.NBT_HUD.payload))
        c.settings["payload"] = str(self.hud_build)                   # a folder of your own stays when switching back
        c.pick("nbt-dash")
        self.assertEqual(c.settings["payload"], str(self.hud_build))
        c.pick("nbt-hud")
        c.settings["backups"] = str(self.backups)
        orig = nbtdash.perform
        nbtdash.perform = lambda a, car, p, b, assume: orig(a, car, p, b, assume, need_qnx=False)
        try:
            c.start("install", wait=True)
            self.assertIsNone(results[-1][2])
            c.start("hud-on", wait=True)
            self.assertEqual(results[-1][1], "hud-on")
        finally:
            nbtdash.perform = orig
        self.assertEqual(made, ["nbt-hud", "nbt-hud"])
        self.assertTrue(Path(self.hud.home, "draw").exists() and not Path(self.dash.home).exists())
        self.assertTrue(any("NBT HUD: connecting" in l for l in lines))
        c.pick("nonsense")
        self.assertEqual(c.app().key, "nbt-dash")


if __name__ == "__main__":
    result = unittest.main(exit=False, verbosity=1).result
    sys.exit(0 if result.wasSuccessful() else 1)
