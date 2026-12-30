# SPDX-License-Identifier: GPL-3.0-only
"""PC tests of the installer's Reboot head unit: which way it goes, the exact bytes it sends, and what it makes of each
answer. Nothing leaves this computer: SSH is a recorder, the car's gateway a socket on 127.0.0.1.
Run from the repository root: python3 -B tests/test_reboot.py"""
import contextlib
import io
import re
import socket
import struct
import sys
import threading
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "installer"))
import gateway_reset  # noqa: E402
import nbtdash  # noqa: E402
import nbtdash_app  # noqa: E402

HARD_RESET = bytes.fromhex("00000004 0001 F4 63 11 01")   # length, diagnosis, tester, head unit, UDS 11 01


def answer(uds):
    return struct.pack(">IH", len(uds) + 2, 1) + b"\x63\xF4" + uds


class HeadUnit:
    """records every command; files: the paths that exist"""

    def __init__(self, files=(), result=(0, b"reset accepted (51 01), rebooting\n")):
        self.files, self.result, self.sent = set(files), result, []

    def run(self, command, stdin=b"", timeout=60):
        self.sent.append(command)
        if command.startswith("test "):
            return (0 if command.split()[-1] in self.files else 1), b""
        if isinstance(self.result, Exception):
            raise self.result
        return self.result

    def close(self):
        pass

    def programs(self):
        return [c for c in self.sent if not c.startswith("test ")]


class Gateway:
    """a gateway that answers each reset request with the next list of frames, on a port of its own"""

    def __init__(self, *replies):
        self.got = []
        self.server = socket.create_server(("127.0.0.1", 0))
        self.port = self.server.getsockname()[1]
        threading.Thread(target=self.serve, args=(replies,), daemon=True).start()

    def serve(self, replies):
        peer, _ = self.server.accept()
        with peer:
            for frames in replies:
                self.got.append(peer.recv(64))
                peer.sendall(b"".join(frames))
            with contextlib.suppress(OSError):
                self.got.append(peer.recv(64))

    @contextlib.contextmanager
    def found(self):
        connect = socket.create_connection

        def here(address, **kw):
            assert address == ("10.0.0.9", 6801), address
            return connect(("127.0.0.1", self.port), timeout=kw["timeout"])
        with mock.patch.object(gateway_reset, "_enet_source", lambda host: None), \
                mock.patch.object(gateway_reset, "_discover_gateway", lambda source: "10.0.0.9"), \
                mock.patch.object(gateway_reset.socket, "create_connection", here):
            yield
        self.server.close()


class Reboot(unittest.TestCase):
    def reboot(self, unit, app=nbtdash.NBT_HUD, say=True):
        self.asked = []
        nbtdash.ASK = lambda question: self.asked.append(question) or say
        self.addCleanup(setattr, nbtdash, "ASK", None)
        self.out = io.StringIO()
        with contextlib.redirect_stdout(self.out):
            car = nbtdash.Car(unit, nbtdash.Layout(app=app)) if unit else None
            return nbtdash.reboot(car, nbtdash.DEFAULT_IP, assume=False)

    def installed(self, app=nbtdash.NBT_HUD, *more, **kw):
        home = nbtdash.Layout(app=app).home
        return HeadUnit({home + "/nbt_reset", *more}, **kw)

    def test_runs_the_apps_nbt_reset_as_valinet_does_and_nothing_else(self):
        for app in nbtdash.APPS.values():
            unit = self.installed(app)
            self.assertEqual(self.reboot(unit, app), "rebooting")
            self.assertEqual(unit.programs(), ["LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib " +
                                               nbtdash.Layout(app=app).home + "/nbt_reset"])
            self.assertEqual(len(self.asked), 1)
            self.assertNotIn("NOT YET PROVEN", self.asked[0])

    def test_no_sends_nothing(self):
        unit = self.installed()
        with self.assertRaises(nbtdash.Stop):
            self.reboot(unit, say=False)
        self.assertEqual(unit.programs(), [])

    def test_a_refusal_is_an_error_and_not_tried_another_way(self):
        with mock.patch.object(gateway_reset, "reset_from_laptop") as gateway:
            with self.assertRaisesRegex(nbtdash.Stop, "7F 11 22"):
                self.reboot(self.installed(result=(2, b"reset refused: 7F 11 22\n")))
            gateway.assert_not_called()

    def test_a_connection_that_ends_is_the_head_unit_going_down(self):
        for result in ((-1, b""), nbtdash.Lost("gone")):
            self.assertEqual(self.reboot(self.installed(result=result)), "rebooting")
            self.assertIn("should be rebooting", self.out.getvalue())

    def test_warns_before_an_unproven_start_is_cut_short(self):
        dash, hud = (nbtdash.Layout(app=a).home for a in (nbtdash.NBT_DASH, nbtdash.NBT_HUD))
        self.reboot(self.installed(nbtdash.NBT_HUD, dash + "/attempt", hud + "/draw-attempt", hud + "/draw-proven",
                                   "/fs/ram3/nbt-aa-slot/unproven"))
        self.assertIn("NOT YET PROVEN: NBT Dash, CarPlay's running version.", self.asked[0])

    def test_warns_about_each_hud_layout_on_its_own(self):
        hud = nbtdash.Layout(app=nbtdash.NBT_HUD).home
        self.reboot(self.installed(nbtdash.NBT_HUD, hud + "/gear-attempt", hud + "/dial-attempt", hud + "/dial-proven",
                                   hud + "/sport-attempt"))
        self.assertIn("NOT YET PROVEN: NBT HUD's Large gear, NBT HUD's Sport.", self.asked[0])

    def test_through_the_gateway_without_ssh_or_without_nbt_reset(self):
        for unit in (None, HeadUnit()):
            gateway = Gateway([struct.pack(">IH", 4, 2) + HARD_RESET[6:],              # its acknowledgement
                               answer(b"\x7F\x11\x78"), answer(b"\x51\x01")])          # wait, then accepted
            with gateway.found():
                self.assertEqual(self.reboot(unit), "rebooting")
            self.assertEqual(gateway.got[0], HARD_RESET)
            self.assertEqual(unit.programs() if unit else [], [])

    def test_the_gateway_way_repeats_when_busy_and_stops_when_refused(self):
        gateway = Gateway([answer(b"\x7F\x11\x21")], [answer(b"\x7F\x11\x22")])
        with gateway.found(), self.assertRaisesRegex(nbtdash.Stop, "7F 11 22"):
            self.reboot(None)
        self.assertEqual(gateway.got[:2], [HARD_RESET, HARD_RESET])

    def test_answers_the_alive_check_and_ignores_other_units(self):
        other = struct.pack(">IH", 5, 1) + b"\x12\xF4\x7F\x11\x22"
        gateway = Gateway([struct.pack(">IH", 0, 0x12)], [other, answer(b"\x51\x01")])
        with gateway.found():
            self.assertEqual(self.reboot(None), "rebooting")
        self.assertEqual(gateway.got[1], bytes.fromhex("00000002 0013 00 F4"))

    def test_discovery_takes_only_the_gateways_identification(self):
        ident = struct.pack(">IH", 4, 0x0011) + b"BMW1"
        replies = [(struct.pack(">IH", 0, 0x0011), ("10.0.0.1", 6811)),   # our own broadcast
                   (b"some other device", ("10.0.0.2", 6811)), (ident, ("10.0.0.9", 6811))]

        class Udp:
            def __init__(self, *args): pass
            def setsockopt(self, *args): pass
            def bind(self, *args): pass
            def settimeout(self, t): pass
            def sendto(self, *args): pass
            def close(self): pass

            def recvfrom(self, n):
                if not replies:
                    raise socket.timeout()
                return replies.pop(0)
        with mock.patch.object(gateway_reset.socket, "socket", Udp):
            self.assertEqual(gateway_reset._discover_gateway(None), "10.0.0.9")
            self.assertIsNone(gateway_reset._discover_gateway(None))

    def test_a_gateway_error_frame_ends_the_reset(self):
        gateway = Gateway([struct.pack(">IH", 0, 0x41)])
        with gateway.found(), self.assertRaisesRegex(nbtdash.Stop, "0041"):
            self.reboot(None)

    def test_no_gateway(self):
        with mock.patch.object(gateway_reset, "_enet_source", lambda host: None), \
                mock.patch.object(gateway_reset, "_discover_gateway", lambda source: None):
            with self.assertRaisesRegex(nbtdash.Stop, "No gateway found"):
                self.reboot(None)

    def test_the_window_app_goes_either_way_and_reports_it(self):
        for signed_in in (True, False):
            results, made = [], []
            unit = self.installed()

            def make(settings, password):
                made.append(1)
                return nbtdash.Car(unit, nbtdash.Layout(app=nbtdash.NBT_HUD))
            c = nbtdash_app.Controller(lambda line: None, lambda question: True, lambda *r: results.append(r), make_car=make)
            c.pick("nbt-hud")
            with mock.patch.object(nbtdash, "can_sign_in", lambda password=None: signed_in), \
                    mock.patch.object(nbtdash, "forget_password"), \
                    mock.patch.object(gateway_reset, "reset_from_laptop") as gateway:
                c.start("reboot", wait=True)
            self.assertEqual(results, [("reboot", "rebooting", None)])
            self.assertFalse(c.busy)
            self.assertEqual((len(made), gateway.call_count), (1, 0) if signed_in else (0, 1))

    def test_nbt_reset_asks_for_the_same_reset(self):
        """the head unit's program and the PC's request are one and the same: 11 01 to 0x63 at port 6801"""
        folder = ROOT / "platform/idrive/reboot"
        self.assertIn("req[2] = {0x11, 0x01}", (folder / "nbt_reset.c").read_text(encoding="utf-8"))
        define = dict(re.findall(r"#define HSFZ_(HOST|PORT|TESTER|HU) (\S+)", (folder / "hsfz.h").read_text(encoding="utf-8")))
        self.assertEqual(define, {"HOST": '"127.0.0.1"', "PORT": "6801", "TESTER": "0xF4", "HU": "0x63"})


if __name__ == "__main__":
    unittest.main()
