# SPDX-License-Identifier: GPL-3.0-only
"""PC tests of the window app's logic (no window needed), against the same fake head unit as the installer tests.
Run from the repository root: python3 -B tests/test_app.py"""
import os
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "installer"))
import fake_unit  # noqa: E402
import nbtdash  # noqa: E402
import nbtdash_app  # noqa: E402
from test_installer import Rig  # noqa: E402


class AppTests(Rig):
    def controller(self, answer=True, car=None):
        self.lines, self.asked, self.results = [], [], []
        def ask(q):
            self.asked.append(q)
            return answer
        def make(settings, password):
            self.made = True
            return car or nbtdash.Car(fake_unit.Transport(), self.layout)
        self.made = False
        c = nbtdash_app.Controller(self.lines.append, ask, lambda *r: self.results.append(r), make_car=make)
        c.settings.update(payload=str(self.payload_dir), backups=str(self.backups))
        return c

    def test_install_through_the_app_asks_and_installs(self):
        c = self.controller()
        orig = nbtdash.perform
        nbtdash.perform = lambda a, car, p, b, assume: orig(a, car, p, b, assume, need_qnx=False)
        try:
            self.assertTrue(c.start("install", wait=True))
            self.assertEqual(self.results[-1][2], None)
            self.assertTrue(self.asked and "Copy NBT Dash" in self.asked[0])
            self.assertTrue(self.home("armed").exists())
            c.start("status", wait=True)
            self.assertEqual(self.results[-1][1], "active")
            self.assertEqual(nbtdash_app.STATE_TEXT[self.results[-1][1]], "Installed and switched on")
        finally:
            nbtdash.perform = orig
        self.assertIsNone(nbtdash.ASK)          # the dialog hook does not outlive the action

    def test_no_in_the_dialog_changes_nothing(self):
        c = self.controller(answer=False)
        orig = nbtdash.perform
        nbtdash.perform = lambda a, car, p, b, assume: orig(a, car, p, b, assume, need_qnx=False)
        try:
            c.start("install", wait=True)
        finally:
            nbtdash.perform = orig
        self.assertIn("Cancelled", self.results[-1][2])
        self.assertFalse(self.home().exists())

    def test_no_build_stops_before_connecting(self):
        (self.payload_dir / "payload.json").unlink()
        c = self.controller()
        c.start("install", wait=True)
        self.assertFalse(self.made)
        self.assertIn("No build to install", self.results[-1][2])
        self.assertTrue(any(l.startswith("STOPPED:") for l in self.lines))

    def test_a_connection_error_is_shown_not_raised(self):
        c = self.controller()
        def broken(settings, password):
            raise nbtdash.Stop("Cannot connect to 169.254.199.99 over SSH")
        c.make_car = broken
        c.start("status", wait=True)
        self.assertIn("Cannot connect", self.results[-1][2])
        self.assertFalse(c.busy)

    def test_a_tab_picked_meanwhile_does_not_change_the_running_action(self):
        c = self.controller()
        seen, orig = [], nbtdash.perform
        def make(settings, password):
            c.pick("nbt-hud")                                # the other tab, during the connect
            c.settings["payload"] = "/elsewhere"
            seen.append(settings["app"])
            return nbtdash.Car(fake_unit.Transport(), self.layout)
        c.make_car = make
        nbtdash.perform = lambda a, car, p, b, assume: seen.append(p)
        try:
            c.start("status", wait=True)
        finally:
            nbtdash.perform = orig
        self.assertEqual(seen, ["nbt-dash", str(self.payload_dir)])

    def test_one_action_at_a_time(self):
        c = self.controller()
        c.busy = True
        self.assertFalse(c.start("status"))

    def test_uninstall_two_steps_through_the_app(self):
        c = self.controller()
        orig = nbtdash.perform
        nbtdash.perform = lambda a, car, p, b, assume: orig(a, car, p, b, assume, need_qnx=False)
        try:
            c.start("install", wait=True)
            Path(self.layout.loaded).write_text("1\n")
            c.start("uninstall", wait=True)
            self.assertEqual(self.results[-1][1], "pending")
            Path(self.layout.loaded).unlink()
            c.start("uninstall", wait=True)
            self.assertEqual(self.results[-1][1], "removed")
        finally:
            nbtdash.perform = orig
        self.assertFalse(self.home().exists())

    def test_settings_never_store_the_password(self):
        c = self.controller()
        self.assertNotIn("password", c.settings)

    def test_password_remembered_only_after_sign_in_and_forgotten_when_unticked(self):
        os.environ["NBTDASH_PASSWORD_FILE"] = str(Path(self.tmp.name, "pw", "password"))
        try:
            def refused(settings, password):
                raise nbtdash.Stop("Login failed")
            c = nbtdash_app.Controller(lambda line: None, lambda q: True, lambda *r: None, make_car=refused)
            c.start("status", "wrong", wait=True, remember=True)
            self.assertIsNone(nbtdash.saved_password())
            c = self.controller()
            c.start("status", "right one", wait=True, remember=True)
            self.assertEqual(nbtdash.saved_password(), "right one")
            if os.name != "nt":
                self.assertEqual(os.stat(nbtdash.password_file()).st_mode & 0o777, 0o600)
            c.start("status", "right one", wait=True, remember=False)
            self.assertIsNone(nbtdash.saved_password())
        finally:
            del os.environ["NBTDASH_PASSWORD_FILE"]

    def test_pip_install_reports_and_never_overrides_a_managed_python(self):
        ran = []

        def run(command, **kw):
            ran.append(command)
            return mock.Mock(returncode=1, stdout="no network\n")
        with mock.patch.object(nbtdash_app.sys, "prefix", nbtdash_app.sys.base_prefix):
            with mock.patch.object(nbtdash_app.os.path, "exists", lambda p: False):
                self.assertEqual(nbtdash_app.pip_install(run), ["no network", "pip failed; see above."])
            with mock.patch.object(nbtdash_app.os.path, "exists", lambda p: True):
                self.assertIn("managed", nbtdash_app.pip_install(run)[0])
        self.assertEqual(len(ran), 1)
        self.assertIn("--user", ran[0])
        with mock.patch.object(nbtdash_app.sys, "prefix", "/a/venv"):
            nbtdash_app.pip_install(run)
        self.assertNotIn("--user", ran[1])

    def test_default_password_file_is_outside_the_repository(self):
        self.assertNotIn("NBTDASH_PASSWORD_FILE", os.environ)
        self.assertNotIn(nbtdash.ROOT, nbtdash.password_file().resolve().parents)


if __name__ == "__main__":
    unittest.main(verbosity=1)
