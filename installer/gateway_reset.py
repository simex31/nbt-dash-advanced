# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Valentin Radu
"""The head unit's reset from this computer, without SSH: through the car's gateway, on the ENET cable.

From valinet/nbt-aacp's main branch (commit 94fa753, installer/nbt_aa_installer.py: _enet_source, _discover_gateway,
_recv_exact and reset_from_laptop), then hardened: only the gateway's own identification answer counts, only the head
unit's answers to us, and the gateway's error frames end the reset. It sends one request,
UDS 11 01 (hardReset) to the head unit (0x63), the same as nbt_reset on the head unit and Tool32's STEUERGERAETE_RESET.
"""
import socket
import struct
import time


class ResetError(Exception):
    pass


def _enet_source(nbt_host):
    """Local 169.254.x.x address facing the NBT (None if the route points elsewhere, e.g. a VPN), so direct ENET
    packets leave through the ENET adapter rather than Wi-Fi."""
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.connect((nbt_host, 9))
            ip = probe.getsockname()[0]
        if ip.startswith('169.254.'):
            return ip
    except OSError:
        pass
    return None


def _discover_gateway(source, timeout=4.0):
    """HSFZ identification broadcast on UDP 6811 -> gateway IP, or None."""
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    if source:
        try:
            sock.bind((source, 0))
        except OSError:
            pass
    deadline = time.monotonic() + timeout
    try:
        sock.sendto(struct.pack('>IH', 0, 0x0011), ('169.254.255.255', 6811))
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                return None
            sock.settimeout(remaining)
            try:
                data, addr = sock.recvfrom(512)
            except socket.timeout:
                return None
            except OSError:
                continue   # another device's oversized datagram or refusal (Windows reports both here)
            # the answer is a 0011 frame with the car's identification; our own broadcast has no payload
            if len(data) > 6 and struct.unpack_from('>IH', data) == (len(data) - 6, 0x0011):
                return addr[0]
    except OSError:
        return None
    finally:
        sock.close()


def _recv_exact(sock, n, deadline):
    data = b''
    while len(data) < n:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise ConnectionError('timeout')
        sock.settimeout(remaining)
        try:
            chunk = sock.recv(n - len(data))
        except socket.timeout:
            raise ConnectionError('timeout')
        if not chunk:
            raise ConnectionError('the gateway closed the connection')
        data += chunk
    return data


def reset_from_laptop(host, log, kind=1, timeout=5.0):
    """Fallback reboot when SSH or nbt_reset is unavailable: discover the car's gateway via HSFZ 6811 broadcast and
    send UDS 11 01 (hardReset) for ECU 0x63 to port 6801, matching scripts/nbt_reset.py."""
    source = _enet_source(host)
    log("  Searching for the car's gateway (HSFZ) ...")
    gateway = _discover_gateway(source)
    if not gateway:
        raise ResetError("No gateway found: check the ENET cable and the ignition, or enter the SSH password.")
    log("  Gateway found: %s" % gateway)
    log("  Sending the reset through the gateway %s (directly from this computer) ..." % gateway)
    try:
        sock = socket.create_connection((gateway, 6801), timeout=timeout,
                                        source_address=(source, 0) if source else None)
    except OSError as exc:
        raise ResetError('cannot reach the gateway %s: %s' % (gateway, exc))
    try:
        payload = bytes([0xF4, 0x63, 0x11, kind])
        frame = struct.pack('>IH', len(payload), 0x0001) + payload
        sock.sendall(frame)
        retries = 0
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            try:
                hdr = _recv_exact(sock, 6, deadline)
                length, ctrl = struct.unpack('>IH', hdr)
                if length > 4096:
                    raise ResetError('invalid HSFZ frame length (%d)' % length)
                body = _recv_exact(sock, length, deadline)
            except ConnectionError:
                break
            if ctrl == 0x0002:                    # gateway ack of our request
                continue
            if ctrl == 0x0012:                    # alive check -> reply with our tester address
                sock.sendall(struct.pack('>IHH', 2, 0x0013, 0x00F4))   # two bytes, as hsfz.h
                continue
            if 0x0040 <= ctrl <= 0x00FF:          # the gateway's own error frames
                raise ResetError('the gateway reported an error (%04X)' % ctrl)
            if ctrl != 0x0001 or body[:2] != bytes([0x63, 0xF4]):   # only the head unit, to us
                continue
            uds = body[2:]
            if uds[:2] == bytes([0x51, kind]):
                log('  the head unit accepted the reset (51 %02X), it is rebooting now' % kind)
                return
            if len(uds) >= 3 and uds[0] == 0x7F and uds[1] == 0x11:
                if uds[2] == 0x78:                # responsePending: wait longer
                    deadline = time.monotonic() + timeout
                    continue
                if uds[2] == 0x21 and retries < 3:  # busyRepeatRequest: retry shortly
                    retries += 1
                    time.sleep(0.25)
                    sock.sendall(frame)
                    deadline = time.monotonic() + timeout
                    continue
                raise ResetError('the head unit refused the reset (7F 11 %02X)' % uds[2])
            raise ResetError('unexpected answer from the gateway: %s' % uds.hex(' '))
        raise ResetError('no answer from the gateway')
    except OSError as exc:
        raise ResetError('the connection to the gateway failed: %s' % exc)
    finally:
        sock.close()
