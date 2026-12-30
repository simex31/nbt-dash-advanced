# SPDX-License-Identifier: GPL-3.0-only
"""PC tests of the installer against a fake head-unit file tree, with sh standing in for the head unit's shell.
Run from the repository root: python3 -B tests/test_installer.py"""
import hashlib
import json
import os
import stat
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "installer"))
import fake_unit  # noqa: E402
import nbtdash  # noqa: E402


class CorruptingTransport(fake_unit.Transport):
    """drops the last byte of every upload, as a flaky cable might"""

    def run(self, command, stdin=b"", timeout=60):
        if command.startswith("cat > "):
            stdin = stdin[:-1]
        return super().run(command, stdin, timeout)


class Rig(unittest.TestCase):
    def setUp(self):
        self.tmp = fake_unit.Folder()
        root = self.tmp.name
        self.layout = nbtdash.Layout(root + "/hu")
        Path(self.layout.plugins, "CarF10").mkdir(parents=True)
        Path(self.layout.plugins, "CarF10", "libCarF10.so").write_bytes(b"another app\n")
        Path(self.layout.plugins, "CarF10", "my layout.json").write_bytes(b"a name with a space\n")
        Path(self.layout.ram).mkdir(parents=True)
        self.backups = Path(root, "backups")
        self.payload_dir = Path(root, "payload")
        self.payload_dir.mkdir()
        (self.payload_dir / "libNbtDash.so").write_bytes(os.urandom(5000))
        (self.payload_dir / "nbt_dash_reader").write_bytes(os.urandom(3000))
        (self.payload_dir / "index.cfg").write_text("sgbd 12 0F1EF0 D73N57E0 engine-dde7-n57.cfg\n")
        (self.payload_dir / "payload.json").write_text(json.dumps({"files": {
            "libNbtDash.so": {"mode": "0644"}, "nbt_dash_reader": {"mode": "0755"}, "index.cfg": {}}}))
        self.car = nbtdash.Car(fake_unit.Transport(), self.layout)

    def tearDown(self):
        self.tmp.cleanup()

    def home(self, name=""):
        return Path(self.layout.home, name) if name else Path(self.layout.home)

    def install(self, car=None):
        payload = nbtdash.load_payload(self.payload_dir)
        nbtdash.install(car or self.car, payload, assume=True, need_qnx=False)


class InstallerTests(Rig):
    def probe_reader(self, exit_code=0):
        """a stand-in reader: records how it was started and writes a probe log"""
        script = (f"#!/bin/sh\necho \"$0 $*\" > {self.tmp.name}/started\necho \"$LD_LIBRARY_PATH\" > {self.tmp.name}/libs\n"
                  f"echo 'probe: every value tried once and one fault scan made' > {self.layout.probe_log}\nexit {exit_code}\n")
        (self.payload_dir / "nbt_dash_reader").write_bytes(fake_unit.for_sh(script).encode())

    def test_probe_without_install_runs_from_ram_and_cleans_up(self):
        self.probe_reader()
        before = sorted(p.name for p in Path(self.layout.plugins).iterdir())
        code = nbtdash.perform("probe", self.car, self.payload_dir, self.backups, assume=True)
        self.assertEqual(code, 0)
        started = fake_unit.from_sh(Path(self.tmp.name, "started").read_text())
        self.assertIn(self.layout.probe_dir + "/nbt_dash_reader --probe " + self.layout.probe_dir, started)
        # the page's environment: over SSH the MOST library's libraries are found only with it
        self.assertEqual(Path(self.tmp.name, "libs").read_text().strip(), "/opt/sys/lib:/lib:/usr/lib:/boot/lib")
        self.assertFalse(Path(self.layout.probe_dir).exists())          # the RAM copy is gone again
        self.assertFalse(self.home().exists())                          # nothing installed
        self.assertEqual(sorted(p.name for p in Path(self.layout.plugins).iterdir()), before)
        logs = list((self.backups.parent / "probes").glob("probe-*.log"))
        self.assertEqual(len(logs), 1)
        self.assertIn("every value tried once", logs[0].read_text())

    def test_probe_uses_the_installed_reader(self):
        self.probe_reader(exit_code=4)
        self.install()
        code = nbtdash.perform("probe", self.car, self.payload_dir, self.backups, assume=True)
        self.assertEqual(code, 4)
        self.assertIn(self.layout.home + "/nbt_dash_reader --probe " + self.layout.home,
                      fake_unit.from_sh(Path(self.tmp.name, "started").read_text()))
        self.assertFalse(Path(self.layout.probe_dir).exists())

    def test_probe_asks_first(self):
        self.probe_reader()
        nbtdash.ASK = lambda question: False
        try:
            with self.assertRaises(nbtdash.Stop):
                nbtdash.perform("probe", self.car, self.payload_dir, self.backups, assume=False)
        finally:
            nbtdash.ASK = None
        self.assertFalse(Path(self.tmp.name, "started").exists())
        self.assertFalse(Path(self.layout.probe_dir).exists())

    def test_writes_only_in_its_folders(self):
        with self.assertRaises(nbtdash.Stop):
            self.car.write("x", b"1", folder=self.layout.ram)

    def test_system_ssh_allows_the_nbts_old_algorithms(self):
        a = nbtdash.ssh_args("169.254.199.99", 31, "root", "true", batch=True)
        self.assertIn("HostKeyAlgorithms=+ssh-rsa", a)
        self.assertIn("MACs=+hmac-sha1", a)
        self.assertEqual(a[a.index("-p") + 1], "31")
        self.assertEqual(a[-2:], ["root@169.254.199.99", "true"])
        self.assertIn("BatchMode=yes", a)
        self.assertIn("PubkeyAcceptedKeyTypes=+ssh-rsa", a)
        self.assertEqual(a[-3], "--")                       # a name starting with - is no option

    def test_libs_copies_both_read_only(self):
        lib = Path(self.layout.hmi_lib)
        lib.mkdir(parents=True)
        for name in nbtdash.HMI_LIBS:
            (lib / name).write_bytes(b"\x7fELF" + os.urandom(2000))
        before = {p.name: (p.read_bytes(), p.stat().st_mtime_ns) for p in lib.iterdir()}
        out = Path(self.tmp.name, "local", "hmi-libs")
        nbtdash.perform("libs", self.car, libs_dir=out)
        for name in nbtdash.HMI_LIBS:
            self.assertEqual((out / name).read_bytes(), before[name][0])
        self.assertEqual({p.name: (p.read_bytes(), p.stat().st_mtime_ns) for p in lib.iterdir()}, before)
        self.assertFalse(Path(self.layout.home).exists())

    def test_libs_stops_without_both_or_on_non_library(self):
        lib = Path(self.layout.hmi_lib)
        lib.mkdir(parents=True)
        out = Path(self.tmp.name, "out")
        (lib / nbtdash.HMI_LIBS[0]).write_bytes(b"\x7fELF1")
        with self.assertRaises(nbtdash.Stop):
            nbtdash.get_libs(self.car, out)
        (lib / nbtdash.HMI_LIBS[1]).write_bytes(b"not a library")
        with self.assertRaises(nbtdash.Stop):
            nbtdash.get_libs(self.car, out)
        self.assertFalse(out.exists())

    def test_check(self):
        self.assertEqual(nbtdash.check(self.car, need_qnx=False), [])
        bad = nbtdash.Car(fake_unit.Transport(), nbtdash.Layout(self.tmp.name + "/nothing"))
        self.assertTrue(nbtdash.check(bad, need_qnx=False))

    def test_check_tells_an_original_nbt_from_another_unit(self):
        class Qnx(fake_unit.Transport):
            def run(self, command, stdin=b"", timeout=60):
                return (0, b"QNX\n") if command == "uname -a" else super().run(command, stdin, timeout)
        car = nbtdash.Car(Qnx(), self.layout)
        self.assertTrue(any("NmeCmdLine" in p for p in nbtdash.check(car)))
        player = Path(self.layout.nbt_player)
        player.parent.mkdir(parents=True)
        player.write_bytes(b"#!/bin/sh\n")
        player.chmod(0o755)
        self.assertEqual(nbtdash.check(car), [])

    def test_a_symlinked_probe_folder_is_not_removed(self):
        class Link(fake_unit.Transport):
            sent = []

            def run(self, command, stdin=b"", timeout=60):
                self.sent.append(command)
                if command.startswith("test -L ") and command.endswith("-probe"):
                    return 0, b""
                return super().run(command, stdin, timeout)
        with self.assertRaisesRegex(nbtdash.Stop, "symbolic link"):
            nbtdash.probe(nbtdash.Car(Link(), self.layout), self.payload_dir, self.backups, assume=True)
        self.assertFalse([c for c in Link.sent if c.startswith("rm ")])

    def test_the_remembered_password_replaces_a_leftover(self):
        path = Path(self.tmp.name, "pw", "password")
        path.parent.mkdir()
        (path.parent / "password.new").write_text("left behind")
        os.environ["NBTDASH_PASSWORD_FILE"] = str(path)
        try:
            nbtdash.remember_password("secret")
            self.assertEqual(nbtdash.saved_password(), "secret")
            self.assertEqual([p.name for p in path.parent.iterdir()], ["password"])
        finally:
            del os.environ["NBTDASH_PASSWORD_FILE"]

    def test_install_writes_only_its_folder_verified_and_arms_last(self):
        before = {p: p.read_bytes() for p in Path(self.layout.plugins, "CarF10").iterdir()}
        self.install()
        for name in ("libNbtDash.so", "nbt_dash_reader", "index.cfg"):
            self.assertEqual(self.home(name).read_bytes(), (self.payload_dir / name).read_bytes())
        if not fake_unit.WINDOWS:                                       # which has no such mode
            self.assertTrue(os.stat(self.home("nbt_dash_reader")).st_mode & stat.S_IXUSR)
        self.assertEqual(self.home("armed").read_bytes(), b"1\n")
        manifest = json.loads(self.home("manifest.json").read_text())["files"]
        self.assertEqual(manifest["index.cfg"], hashlib.sha256((self.payload_dir / "index.cfg").read_bytes()).hexdigest())
        self.assertFalse([p for p in self.home().iterdir() if p.name.endswith(".new")])
        self.assertEqual({p: p.read_bytes() for p in Path(self.layout.plugins, "CarF10").iterdir()}, before)
        self.assertFalse(self.backups.exists())             # a backup is a button of its own
        self.assertEqual(nbtdash.status(self.car), "active")

    def test_backup_saves_every_plugin(self):
        backup = nbtdash.perform("backup", self.car, backups=self.backups)
        self.assertEqual((backup / "Plugins" / "CarF10" / "libCarF10.so").read_bytes(), b"another app\n")
        self.assertIn("Plugins/CarF10/libCarF10.so", json.loads((backup / "SHA256SUMS.json").read_text()))
        self.assertEqual((backup / "Plugins" / "CarF10" / "my layout.json").read_bytes(), b"a name with a space\n")

    def test_a_missing_answer_stops_a_backup(self):
        class Silent(fake_unit.Transport):
            def run(self, command, stdin=b"", timeout=60):
                code, out = super().run(command, stdin, timeout)
                return code, b"" if command.startswith("if [ -L") else out
        with self.assertRaises(nbtdash.Lost):
            nbtdash.backup(nbtdash.Car(Silent(), self.layout), self.backups)

    def test_an_interrupted_install_can_be_uninstalled(self):
        class Unplugged(fake_unit.Transport):
            def run(self, command, stdin=b"", timeout=60):
                if "nbt_dash_reader" in command:
                    raise nbtdash.Lost("No answer")
                return super().run(command, stdin, timeout)
        for loaded in (False, True):
            self.install()
            (self.payload_dir / "libNbtDash.so").write_bytes(os.urandom(4000))
            with self.assertRaises(nbtdash.Stop):
                self.install(nbtdash.Car(Unplugged(), self.layout))
            self.assertEqual(nbtdash.status(self.car), "incomplete")
            with self.assertRaises(nbtdash.Stop):
                nbtdash.set_enabled(self.car, True, assume=True)
            if loaded:                                       # iDrive still has the old library open
                Path(self.layout.loaded).write_text("1\n")
                self.assertEqual(nbtdash.uninstall(self.car, assume=True), "pending")
                self.assertTrue(self.home("libNbtDash.so").exists())
                Path(self.layout.loaded).unlink()
            self.assertEqual(nbtdash.uninstall(self.car, assume=True), "removed")
            self.assertFalse(self.home().exists())

    def test_output_after_the_exit_status_is_not_lost(self):
        class Late:
            """the exit status is there at once, the output a few looks later, the end after that"""
            looks, closed, end = 0, False, True
            def recv_ready(self):
                self.looks += 1
                return self.looks == 4
            eof_received = property(lambda self: self.end and self.looks > 4)
            def recv(self, n): return b"F\n"
            def recv_stderr_ready(self): return False
            def exit_status_ready(self): return True
            def recv_exit_status(self): return 0
        self.assertEqual(nbtdash.drain(Late(), 5), (0, b"F\n"))
        cut = Late()
        cut.end = False
        with self.assertRaises(nbtdash.Lost):
            nbtdash.drain(cut, 0.2)

    def test_a_bad_upload_replaces_nothing_and_leaves_the_app_off(self):
        self.install()
        old = self.home("libNbtDash.so").read_bytes()
        (self.payload_dir / "libNbtDash.so").write_bytes(b"a new version")
        flaky = nbtdash.Car(CorruptingTransport(), self.layout)
        with self.assertRaises(nbtdash.Stop) as e:
            self.install(flaky)
        self.assertIn("switched off", str(e.exception))
        self.assertEqual(self.home("libNbtDash.so").read_bytes(), old)
        self.assertFalse(self.home("armed").exists())
        self.assertEqual(nbtdash.status(self.car), "incomplete")

    def test_reinstall_clears_the_startup_guard(self):
        self.install()
        self.home("disabled").write_text("too many starts\n")
        self.home("attempt").write_text("3\n")
        self.install()
        self.assertFalse(self.home("disabled").exists() or self.home("attempt").exists())
        self.assertEqual(nbtdash.status(self.car), "active")

    def test_names_outside_the_folder_are_refused(self):
        for name in ("../x", "..", ".", "a/b", "", "-rf"):
            with self.assertRaises(nbtdash.Stop):
                self.car.write(name, b"x")
            with self.assertRaises(nbtdash.Stop):
                self.car.remove(name)
        bad = self.payload_dir / "payload.json"
        bad.write_text(json.dumps({"files": {"../../etc/passwd": {}}}))
        with self.assertRaises(nbtdash.Stop):
            nbtdash.load_payload(self.payload_dir)
        bad.write_text(json.dumps({"files": {"armed": {}}}))
        with self.assertRaises(nbtdash.Stop):
            nbtdash.load_payload(self.payload_dir)

    def test_a_symlinked_folder_is_left_alone(self):
        target = Path(self.tmp.name, "elsewhere")
        target.mkdir()
        (target / "precious").write_text("keep")
        try:
            os.symlink(target, self.layout.home)
        except OSError as e:
            if not fake_unit.WINDOWS:
                raise
            self.skipTest(f"Windows allows no symbolic link here: {e}")
        self.assertTrue(nbtdash.check(self.car, need_qnx=False))
        with self.assertRaises(nbtdash.Stop):
            self.install()
        with self.assertRaises(nbtdash.Stop):
            nbtdash.uninstall(self.car, assume=True)
        self.assertEqual((target / "precious").read_text(), "keep")

    def test_status_sees_a_changed_file(self):
        self.install()
        self.home("index.cfg").write_text("changed by hand\n")
        self.assertEqual(nbtdash.status(self.car), "incomplete")
        with self.assertRaises(nbtdash.Stop):
            nbtdash.set_enabled(self.car, True, assume=True)

    def test_disable_and_enable(self):
        self.install()
        nbtdash.set_enabled(self.car, False, assume=True)
        self.assertEqual(nbtdash.status(self.car), "disabled")
        self.home("attempt").write_text("3\n")
        self.home("active").write_text("1\n")             # a first display that was interrupted
        nbtdash.set_enabled(self.car, True, assume=True)
        self.assertEqual(nbtdash.status(self.car), "active")
        self.assertFalse(self.home("attempt").exists() or self.home("active").exists())

    def test_uninstall_in_two_steps_when_loaded(self):
        self.install()
        Path(self.layout.loaded).write_text("1\n")          # iDrive has the page loaded
        self.assertEqual(nbtdash.uninstall(self.car, assume=True), "pending")
        self.assertFalse(self.home("armed").exists())
        self.assertTrue(self.home("libNbtDash.so").exists())
        self.assertEqual(nbtdash.uninstall(self.car, assume=True), "pending")   # not restarted yet
        Path(self.layout.loaded).unlink()                    # the restart: /fs/ram3 is empty again
        self.assertEqual(nbtdash.uninstall(self.car, assume=True), "removed")
        self.assertFalse(self.home().exists())
        self.assertFalse(Path(self.layout.pending).exists())
        self.assertEqual(Path(self.layout.plugins, "CarF10", "libCarF10.so").read_bytes(), b"another app\n")
        self.assertEqual(nbtdash.uninstall(self.car, assume=True), "absent")

    def test_an_upgrade_removes_files_the_new_release_no_longer_has(self):
        (self.payload_dir / "old.cfg").write_bytes(b"x\n")
        spec = self.payload_dir / "payload.json"
        files = json.loads(spec.read_text())["files"]
        spec.write_text(json.dumps({"files": dict(files, **{"old.cfg": {}})}))
        self.install()
        spec.write_text(json.dumps({"files": files}))
        self.install()
        self.assertFalse(self.home("old.cfg").exists())
        self.assertEqual(nbtdash.uninstall(self.car, assume=True), "removed")

    def test_a_damaged_manifest_blocks_neither_status_nor_uninstall(self):
        self.install()
        self.home("manifest.json").write_bytes(b"{")
        self.assertEqual(nbtdash.status(self.car), "incomplete")
        self.assertEqual(nbtdash.uninstall(self.car, assume=True), "kept")   # the payload's names are unknown
        self.install()
        self.assertEqual(nbtdash.status(self.car), "active")

    def test_payload_names_and_modes_are_checked(self):
        spec = self.payload_dir / "payload.json"
        for files in ({"..\\x": {}}, {"-rf": {}}, {"index.cfg": {"mode": "0644; reboot"}}):
            spec.write_text(json.dumps({"files": files}))
            with self.assertRaises(nbtdash.Stop):
                nbtdash.load_payload(self.payload_dir)

    def test_a_manifest_name_outside_the_folder_is_damage(self):
        self.install()
        self.home("manifest.json").write_text(json.dumps({"files": {"../CarF10/libCarF10.so": "0", "a*": "0"}}))
        self.assertEqual(nbtdash.status(self.car), "incomplete")
        self.install()
        self.assertEqual(Path(self.layout.plugins, "CarF10", "libCarF10.so").read_bytes(), b"another app\n")
        self.assertEqual(nbtdash.status(self.car), "active")

    def test_enable_is_refused_during_an_uninstall(self):
        self.install()
        Path(self.layout.pending).write_text("")
        with self.assertRaises(nbtdash.Stop):
            nbtdash.set_enabled(self.car, True, assume=True)

    def test_no_exit_status_is_a_lost_connection(self):
        class Cut:
            closed = eof_received = True
            def recv_ready(self): return False
            def recv_stderr_ready(self): return False
            def exit_status_ready(self): return True
            def recv_exit_status(self): return -1
        with self.assertRaises(nbtdash.Lost):
            nbtdash.drain(Cut(), 1)

    def test_uninstall_keeps_files_it_did_not_install(self):
        self.install()
        self.home("my-notes.txt").write_text("mine")
        self.assertEqual(nbtdash.uninstall(self.car, assume=True), "kept")
        self.assertEqual(sorted(p.name for p in self.home().iterdir()), ["my-notes.txt"])

    def test_no_build_no_install(self):
        (self.payload_dir / "payload.json").unlink()
        with self.assertRaises(nbtdash.Stop):
            nbtdash.load_payload(self.payload_dir)

    def test_cancel_changes_nothing(self):
        payload = nbtdash.load_payload(self.payload_dir)
        import builtins
        real = builtins.input
        builtins.input = lambda prompt="": "no"
        try:
            with self.assertRaises(nbtdash.Stop):
                nbtdash.install(self.car, payload, assume=False, need_qnx=False)
        finally:
            builtins.input = real
        self.assertFalse(self.home().exists())

    def test_faults_reads_the_record_and_names_the_codes(self):
        import io
        import contextlib
        import faulttexts
        record = ("F1 3 9000 2\nU 12 read 00 0 2\nD 140101 09\nD 123456 08\n"
                  "U 18 unreachable 31 0 0\n")
        Path(self.layout.faults).write_bytes(record.encode())
        before = sorted(str(p) for p in Path(self.tmp.name, "hu").rglob("*"))
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(nbtdash.perform("faults", self.car, self.payload_dir, self.backups), record)
        text = out.getvalue()
        self.assertIn("Engine (12): 2 fault codes", text)
        self.assertIn("140101  active now", text)
        self.assertIn("Misfire cylinder 1", text)                   # from dtc-texts.txt
        self.assertIn("123456  stored", text)
        self.assertIn("no description in the table", text)
        self.assertIn("Gearbox (18): the head unit would not pass the request on (NRC 31 requestOutOfRange)", text)
        self.assertEqual(sorted(str(p) for p in Path(self.tmp.name, "hu").rglob("*")), before)   # nothing written
        saved = list(Path(self.backups).parent.joinpath("faults").glob("faults-*.txt"))
        self.assertEqual(len(saved), 1)
        self.assertEqual(saved[0].read_text(), record)
        # a saved copy reads the same without a car
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            nbtdash.faults(record_file=saved[0])
        self.assertIn("Misfire cylinder 1", out.getvalue())
        # only a whole, empty reply is "no fault codes"
        lines = faulttexts.describe("F1 1 1 1\nU 12 read 00 2 0\n", {})
        self.assertIn("incomplete", lines[0])
        self.assertEqual(faulttexts.describe("F1 1 1 1\nU 12 read 00 0 0\n", {}), ["Engine (12): no fault codes"])
        self.assertIn("does not parse", faulttexts.describe("garbage")[0])
        # the reader's description on a D line: used when the PC's table has none, the table's wins otherwise
        record = "F1 1 1 1\nU 12 read 00 0 2\nD 140101 09 From the car\nD 654321 08 Only in the car record\n"
        lines = faulttexts.describe(record, {(0x12, 0x140101): "Misfire cylinder 1"})
        self.assertIn("Misfire cylinder 1", lines[1])
        self.assertIn("Only in the car record", lines[2])

    def test_faults_without_a_scan_says_how(self):
        import io
        import contextlib
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertIsNone(nbtdash.perform("faults", self.car, self.payload_dir, self.backups))
        self.assertIn("No fault scan yet", out.getvalue())

    def test_commands_outside_the_app_are_refused_before_sending(self):
        """as nbt-aacp's refused(): checked on every command, whatever builds it. Nothing here is run: the
        transport only records what would have been sent"""
        sent = []

        class Recorder:
            def run(self, command, stdin=b"", timeout=60):
                sent.append(command)
                return 0, b""

        car = nbtdash.Car(Recorder(), self.layout)
        l = self.layout
        home, ram, other, top = l.home, l.ram, l.plugins + "/CarF10", self.tmp.name
        refused = [
            f"rm -r {top}", f"rm -f {other}/libCarF10.so", f"rm -r {l.plugins}", f"rm -f {home}/../CarF10/x",
            f"rm -f {home}/*", f"rm -f {home}/.", f"mv {home}/a {top}/x", f"touch {ram}/nbt-aa-hmi-down",
            f"cat > {other}/x", f"cat x >> {home}/y", "kill 1", "slay HmiMain3D", "shutdown", "reboot",
            f"cat {home}/a | sh", "rm -f $HOME", "rm -f `id`", f"rm -f {home}/a; rm -r {top}",
            f"test -f a && rm -r {l.plugins}", f"chmod 0777 {other}", "sh -c true", f"rm -f {home}/a &",
            f"LD_PRELOAD=/x {home}/nbt_dash_reader", f"rm -x {home}/a", f"{other}/libCarF10.so",
            # what shlex read otherwise than sh does: quoted or escaped operators, a # inside a word
            f"rm -rf '{home}/x' '&&' cat {top}", f"rm -rf '{home}/x' ';' cat /", f"rm -rf {home}/x \\; cat /",
            f"rm -rf {home}/foo# {top}", f"echo a#; rm -r {top}", f"echo \"$(rm -r {top})\"", f"cat {home}/a '>' {home}/b",
            "'if' cat x", f"'LD_LIBRARY_PATH=/x' cat {home}/a",
        ]
        for command in refused:
            self.assertIsNotNone(nbtdash.refused(command, l), command)
            with self.assertRaises(nbtdash.Stop):
                car.run(command)
        self.assertEqual(sent, [])
        allowed = [
            f"rm -f {home}/armed", f"cat > {home}/armed.new", f"chmod 0644 {home}/a.new && mv {home}/a.new {home}/a",
            f"rm -r {home}", f"mkdir -p {home}", f"touch {l.pending}", f"rm -rf {l.probe_dir} && mkdir -p {l.probe_dir}",
            f"cat {other}/libCarF10.so", f"cat '{other}/a$b`c'", f"ls -a1 '{other}/a;b c'",
            f"cat {nbtdash.q(other + '/a' + chr(39) + ';')}", f"ls -a1 {l.plugins}", "uname -a", f"test -L {home}",
            f"if [ -L {home} ]; then echo L; elif [ -d {home} ]; then echo D; else echo '?'; fi",
            f"LD_LIBRARY_PATH=/opt/sys/lib PATH=/bin {l.probe_dir}/nbt_dash_reader --probe {l.probe_dir}",
        ]
        for command in allowed:
            self.assertIsNone(nbtdash.refused(command, l), command)
            car.run(command)
        self.assertEqual(sent, allowed)

    def test_save_logs_copies_every_log_and_changes_nothing(self):
        self.install()
        Path(self.layout.page_log).write_text("1.000 load: attempt recorded\n")
        Path(self.layout.page_log + ".old").write_text("0.500 older\n")
        Path(self.layout.reader_log).write_text("reader ok\n")
        before = sorted(p.name for p in self.home().iterdir())
        target = nbtdash.save_logs(self.car, self.backups.parent / "logs")
        names = sorted(p.name for p in target.iterdir())
        for name in ("nbtdash-page.log", "nbtdash-page.log.old", "nbtdash-reader.log", "state.txt"):
            self.assertIn(name, names)
        self.assertEqual((target / "nbtdash-page.log.old").read_text(), "0.500 older\n")
        self.assertTrue(target.name.startswith("nbt-dash-"))
        self.assertIn("armed", (target / "state.txt").read_text())
        self.assertEqual(self.home("version").read_text(), nbtdash.version() + "\n")   # for OPTION > About
        self.assertEqual(before, sorted(p.name for p in self.home().iterdir()))

    def test_install_refuses_a_connector_id_or_name_another_plugin_uses(self):
        Path(self.layout.plugins, "CarF10", "CarF10.manifest").write_text(
            "<plugin><name>CarF10</name><config><dependencies><pluginAppConnector><type>Etch</type><id>237</id>"
            "</pluginAppConnector></dependencies></config></plugin>\n")
        payload = nbtdash.load_payload(self.payload_dir)
        payload["NbtDash.manifest"] = (b"<plugin><name>NbtDash</name>\n<id>237</id></plugin>\n", "0644")
        problems = nbtdash.check(self.car, payload, need_qnx=False)
        self.assertTrue(any("237" in p and "CarF10" in p for p in problems), problems)
        with self.assertRaises(nbtdash.Stop):
            nbtdash.install(self.car, payload, assume=True, need_qnx=False)
        self.assertFalse(self.home().exists())
        payload["NbtDash.manifest"] = (b"<plugin><name>NbtDash</name><id>239</id></plugin>\n", "0644")
        self.assertEqual(nbtdash.check(self.car, payload, need_qnx=False), [])
        payload["NbtDash.manifest"] = (b"<plugin><name>CarF10</name><id>239</id></plugin>\n", "0644")
        self.assertTrue(any("same name" in p for p in nbtdash.check(self.car, payload, need_qnx=False)))


try:
    import paramiko
except ImportError:
    paramiko = None


@unittest.skipUnless(paramiko, "paramiko is not installed")
class SignInTests(unittest.TestCase):
    """the sign-in against a small SSH server on this PC"""

    def setUp(self):
        import socket
        self.tmp = fake_unit.Folder()
        os.environ["NBTDASH_PASSWORD_FILE"] = str(Path(self.tmp.name, "home", "password"))
        self.key, self.tried = paramiko.RSAKey.generate(2048), []
        self.listener = socket.create_server(("127.0.0.1", 0))
        self.port = self.listener.getsockname()[1]
        import threading
        self.open = []
        self.thread = threading.Thread(target=self.serve, daemon=True)
        self.thread.start()

    def tearDown(self):
        import socket
        try:
            self.listener.shutdown(socket.SHUT_RDWR)   # on Linux close() alone leaves accept() waiting
        except OSError:
            pass
        self.listener.close()
        self.thread.join(5)
        for transport in self.open:
            transport.close()
        nbtdash.ASK = None
        del os.environ["NBTDASH_PASSWORD_FILE"]
        self.tmp.cleanup()

    def serve(self):
        test = self

        class Server(paramiko.ServerInterface):
            def get_allowed_auths(self, username): return "password"
            def check_auth_password(self, username, password):
                test.tried.append(password)
                return paramiko.AUTH_SUCCESSFUL if password == "right" else paramiko.AUTH_FAILED
        while True:
            try:
                sock, _ = self.listener.accept()
            except OSError:
                return
            t = paramiko.Transport(sock)
            t.add_server_key(self.key)
            self.open.append(t)
            try:
                t.start_server(server=Server())
            except (paramiko.SSHException, EOFError):
                pass

    def connect(self, password, batch=True):
        nbtdash.SshTransport("127.0.0.1", self.port, "root", password=password, batch=batch).close()

    def test_a_wrong_password_is_named(self):
        with self.assertRaises(nbtdash.Stop) as e:
            self.connect("wrong")
        self.assertIn("Wrong password", str(e.exception))

    def test_the_terminal_asks_again(self):
        import getpass
        real, getpass.getpass = getpass.getpass, lambda prompt="": "right"
        try:
            self.connect("wrong", batch=False)
        finally:
            getpass.getpass = real
        self.assertEqual(self.tried, ["wrong", "right"])

    def test_a_changed_key_gets_no_password_unless_trusted(self):
        self.connect("right")
        self.assertTrue(nbtdash.known_hosts_file().is_file())
        self.connect("right")                                # the same key: no question
        self.key, asked = paramiko.RSAKey.generate(2048), []
        self.tried.clear()
        nbtdash.ASK = lambda question: asked.append(question)
        with self.assertRaises(nbtdash.Stop):
            self.connect("right")
        self.assertEqual((len(asked), self.tried), (1, []))
        nbtdash.ASK = lambda question: True
        self.connect("right")
        nbtdash.ASK = None
        self.connect("right")                                # trusted from now on
        self.assertEqual(self.tried, ["right", "right"])


if __name__ == "__main__":
    unittest.main(verbosity=1)
