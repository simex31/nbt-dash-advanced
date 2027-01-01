# SPDX-License-Identifier: GPL-3.0-only
"""PC tests of nbt_hud --lever as a process (tests/lever_host.cpp), beside NBT Dash's own reader built for a PC: who is on the tunnel
when, and what ends it. Run from the repository root: python3 -B tests/test_hud_lever_process.py"""
import fcntl
import os
import shutil
import signal
import subprocess
import tempfile
import threading
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CXX = os.environ.get("CXX", "g++")


def ms():
    return int(time.clock_gettime(time.CLOCK_MONOTONIC) * 1000)


def free(path):
    """does nobody hold the lock on it?"""
    if not path.exists():
        return True
    with open(path, "r+") as f:
        try:
            fcntl.lockf(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
            return True
        except OSError:
            return False


def until(what, seconds=3.0):
    end = time.time() + seconds
    while time.time() < end:
        if what():
            return True
        time.sleep(0.005)
    return bool(what())


class LeverProcess(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = Path(tempfile.mkdtemp(prefix="nbthud-lever-"))
        flags = ["-std=gnu++98", "-Wall", "-Wextra", "-Werror", f"-I{ROOT}"]
        cls.lever = cls.dir / "nbt_hud"
        subprocess.run([CXX, *flags, f'-DNBTHUD_ROOT="{cls.dir}/hu"', str(ROOT / "tests/lever_host.cpp"), "-o", str(cls.lever)], check=True)
        cls.reader = cls.dir / "nbt_dash_reader"
        subprocess.run([CXX, "-std=gnu++11", "-Wall", "-Wextra", "-Werror", f"-I{ROOT}", "-DNBTDASH_HOST_LINK", str(ROOT / "apps/nbt-dash/reader/main.cpp"),
                        "-o", str(cls.reader)], check=True)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir)

    def setUp(self):
        self.hu = self.dir / "hu"
        shutil.rmtree(self.hu, ignore_errors=True)
        self.home = self.hu / "var/opt/hmi/data/rw/Plugins/NbtHud"
        self.ram = self.hu / "fs/ram3"
        dash = self.hu / "var/opt/hmi/data/rw/Plugins/NbtDash"
        for d in (self.home, self.ram, dash):
            d.mkdir(parents=True)
        for f in (ROOT / "profiles").iterdir():
            shutil.copy(f, dash)
        for name in ("armed", "draw", "lever"):
            (self.home / name).write_text("1\n")
        self.link = self.hu / "link"
        self.started = []
        self.wanting = False
        self.over = False
        self.thread = threading.Thread(target=self.files)
        self.thread.start()

    def tearDown(self):
        self.over = True
        self.thread.join()
        for p in self.started:
            if p.poll() is None:
                p.send_signal(signal.SIGCONT)
                p.kill()
            p.wait()

    def replace(self, name, text):
        (self.ram / (name + ".t")).write_text(text)
        (self.ram / (name + ".t")).replace(self.ram / name)

    def files(self):
        """the service's word, all the time, and NBT Dash's page while it is open"""
        while not self.over:
            self.replace("nbthud-lever-ask", f"{ms()}\n")
            if self.wanting:
                self.replace("nbtdash-want", f"W1 {ms()} 3 0\n")
            time.sleep(0.05)

    def start(self, program, *args):
        env = dict(os.environ, NBTDASH_ROOT=str(self.hu))
        p = subprocess.Popen([str(program), *args], env=env, stdout=subprocess.DEVNULL)
        self.started.append(p)
        return p

    def events(self, what):
        f = self.hu / "events"
        return [int(line.split()[1]) for line in f.read_text().splitlines() if line.startswith(what)] if f.exists() else []

    def connected(self):
        return not free(self.link)

    def registering(self):
        log = self.ram / "nbtdash-reader.log"
        return log.exists() and "registering" in log.read_text()

    def up(self):
        p = self.start(self.lever, "--lever")
        self.assertTrue(until(lambda: (self.ram / "nbthud-lever").exists()))
        self.assertTrue((self.ram / "nbthud-lever").read_text().startswith("L1 3 "))
        self.assertTrue(self.connected())
        return p

    def page_opens(self):
        """as NBT Dash's page: the want file first, then the reader"""
        self.replace("nbtdash-want", f"W1 {ms()} 3 0\n")
        self.wanting = True
        return self.start(self.reader)

    def test_nbt_dash_gets_the_tunnel_alone(self):
        lever = self.up()
        connects = len(self.events("connect"))
        dash = self.page_opens()
        self.assertTrue(until(self.registering))
        self.assertFalse(self.connected())                     # gone before NBT Dash's reader connects
        self.assertIsNone(lever.poll())                        # the same process, without a link
        time.sleep(1.5)
        self.assertEqual(len(self.events("connect")), connects)
        self.wanting = False                                   # the page closed, its reader not yet: it still has the lock
        (self.ram / "nbtdash-want").unlink()
        time.sleep(3)
        self.assertIsNone(dash.poll())
        self.assertEqual(len(self.events("connect")), connects)
        self.assertTrue(until(lambda: dash.poll() is not None, 12))
        ended = ms()
        self.assertTrue(until(self.connected, 8))
        self.assertGreaterEqual(self.events("connect")[-1] - ended, 4500)
        self.assertIsNone(lever.poll())

    def test_nbt_dash_waits_for_one_that_is_slow_to_leave(self):
        lever = self.up()
        lever.send_signal(signal.SIGSTOP)
        self.page_opens()
        time.sleep(0.4)
        self.assertTrue(self.connected() and not self.registering())
        lever.send_signal(signal.SIGCONT)
        self.assertTrue(until(self.registering))
        self.assertFalse(self.connected())

    def test_nbt_dash_does_not_wait_for_ever(self):
        lever = self.up()
        lever.send_signal(signal.SIGSTOP)
        self.page_opens()
        self.assertTrue(until(self.registering, 3))

    def test_no_link_while_another_app_reads(self):
        with open(self.ram / "boost-and-torque-reader.lock", "w") as f:
            fcntl.lockf(f, fcntl.LOCK_EX)
            self.start(self.lever, "--lever")
            time.sleep(1)
            self.assertEqual(self.events("connect"), [])
        self.assertTrue(until(self.connected, 7))
        with open(self.ram / "boost-and-torque-reader.lock", "w") as f:    # and off it when one comes
            self.assertTrue(until(lambda: self.try_lock(f)))
            self.assertTrue(until(lambda: not self.connected(), 1))

    @staticmethod
    def try_lock(f):
        try:
            fcntl.lockf(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
            return True
        except OSError:
            return False

    def test_hud_rpm_off_ends_every_request(self):
        for _ in range(3):
            lever = self.up()
            time.sleep(0.7)
            (self.home / "draw").unlink()                      # the service's word goes on: this process looks for itself
            off = ms()
            time.sleep(4)
            self.assertEqual([t for t in self.events("send") if t > off + 5], [])
            self.assertFalse(self.connected() or (self.ram / "nbthud-lever").exists())
            self.assertIsNone(lever.poll())
            (self.home / "draw").write_text("1\n")
            self.assertTrue(until(self.connected, 2))
            lever.terminate()
            lever.wait()
            (self.ram / "nbthud-lever").unlink(missing_ok=True)

    def test_unticked_and_ticked_again(self):
        for after in (0, 0.02, 0.05, 0.1, 0.15, 0.2, 0.25, 0.3, 0.4, 0.5):
            first = self.start(self.lever, "--lever")
            time.sleep(0.3)
            (self.home / "lever").unlink()
            time.sleep(after)
            (self.home / "lever").write_text("1\n")
            second = self.start(self.lever, "--lever")
            time.sleep(1.3)
            self.assertEqual([p.poll() is None for p in (first, second)].count(True), 1, f"ticked again after {after} s")
            (self.home / "lever").unlink()
            self.assertTrue(until(lambda: first.poll() is not None and second.poll() is not None, 1))
            (self.home / "lever").write_text("1\n")

    def test_one_that_still_holds_the_lock(self):
        for held, stays in ((0.6, True), (2.0, False)):        # on its way out, or there to stay
            with open(self.ram / "nbthud-lever.lock", "w") as f:
                fcntl.lockf(f, fcntl.LOCK_EX)
                p = self.start(self.lever, "--lever")
                time.sleep(held)
            time.sleep(0.5)
            self.assertEqual(p.poll(), None if stays else 4)
            p.kill()
            p.wait()

    def test_a_link_that_is_lost(self):
        lever = self.up()
        (self.hu / "lost").write_text("1\n")
        self.assertTrue(until(lambda: not self.connected(), 1))
        (self.hu / "lost").unlink()
        time.sleep(0.3)
        self.assertIsNone(lever.poll())
        args = Path(f"/proc/{lever.pid}/cmdline").read_bytes().split(b"\0")
        self.assertEqual(args[1:4], [b"--lever", b"1", b"0"])
        self.assertTrue(28000 < int(args[4]) - ms() <= 30000)
        self.assertEqual(len(self.events("connect")), 1)
        self.assertFalse([f for f in os.listdir(f"/proc/{lever.pid}/fd") if os.path.realpath(f"/proc/{lever.pid}/fd/{f}") == str(self.link)])

    def test_what_ends_it(self):
        for name, folder in (("nbthud-stop", self.ram), ("disabled", self.home)):
            lever = self.up()
            time.sleep(2)
            (folder / name).write_text("1\n")
            self.assertTrue(until(lambda: lever.poll() is not None, 1))
            (folder / name).unlink()
            (self.ram / "nbthud-lever").unlink(missing_ok=True)
        # a stop file from before, which the service is about to remove
        (self.ram / "nbthud-stop").write_text("1\n")
        lever = self.start(self.lever, "--lever")
        time.sleep(0.5)
        (self.ram / "nbthud-stop").unlink()
        self.assertTrue(until(self.connected))


if __name__ == "__main__":
    unittest.main()
