# SPDX-License-Identifier: GPL-3.0-only
"""fault codes from the head unit's fault record, with descriptions, for the PC app

The record is the one the reader writes for the page (core/records.hpp):
    F1 <scan> <ms> <units> / U <unit> <state> <nrc> <flags> <count> / D <code> <status> [<description>]
The reader adds the description from its copy of dtc-texts.txt; the PC app uses the copy next to this file and
falls back on the record's (see the file's header for where the texts come from)."""
from pathlib import Path

TEXTS = Path(__file__).resolve().parent / "dtc-texts.txt"
UNITS = {0x12: "Engine", 0x13: "Engine 2", 0x18: "Gearbox"}
STATES = {
    "read": "read",
    "notread": "not read yet",
    "refused": "the unit refused the request",
    "silent": "no answer",
    "unreachable": "the head unit would not pass the request on",
}
NRC = {0x10: "generalReject", 0x11: "serviceNotSupported", 0x12: "subFunctionNotSupported",
       0x13: "incorrectMessageLength", 0x14: "responseTooLong", 0x21: "busyRepeatRequest",
       0x22: "conditionsNotCorrect", 0x24: "requestSequenceError", 0x25: "noResponseFromSubnetComponent",
       0x31: "requestOutOfRange", 0x33: "securityAccessDenied", 0x78: "responsePending",
       0x7E: "subFunctionNotSupportedInActiveSession", 0x7F: "serviceNotSupportedInActiveSession"}


def load_texts(path=TEXTS):
    """{(unit, code): text}; the first line for a code wins, so the original entries come before PR #19's"""
    texts = {}
    try:
        lines = Path(path).read_text(encoding="ascii", errors="replace").splitlines()
    except OSError:
        return texts
    for line in lines:
        if not line.startswith("C ") or "|" not in line:
            continue
        head, text = line[2:].split("|", 1)
        parts = head.split()
        if len(parts) != 2 or len(parts[1]) != 6:
            continue
        try:
            code = int(parts[1], 16)
            units = [int(u, 16) for u in parts[0].split(",")]
        except ValueError:
            continue
        text = "".join(c if " " <= c <= "~" else " " for c in text.strip())[:160]
        for unit in units:
            texts.setdefault((unit, code), text)
    return texts


def status_words(status):
    """ISO 14229-1 status bits, the way the page sorts them (active, pending, stored)"""
    if status & 0x01:
        words = ["active now"]
    elif status & 0x04 and not status & 0x08:
        words = ["pending"]
    else:
        words = ["stored"]
    if status & 0x80:
        words.append("warning lamp")
    return ", ".join(words)


def parse(record):
    """[(unit, state, nrc, flags, [(code, status, text)])], or None when the record does not parse"""
    lines = record.splitlines()
    if not lines or not lines[0].startswith("F1 "):
        return None
    units, current = [], None
    for line in lines[1:]:
        f = line.split()
        try:
            if f[0] == "U" and len(f) == 6:
                current = (int(f[1], 16), f[2], int(f[3], 16), int(f[4]), [])
                units.append(current)
            elif f[0] == "D" and len(f) >= 3 and current is not None:
                current[4].append((int(f[1], 16), int(f[2], 16), line.split(None, 3)[3] if len(f) > 3 else ""))
            else:
                return None
        except (ValueError, IndexError):
            return None
    return units


def describe(record, texts=None):
    """the lines the PC app prints for one fault record"""
    texts = load_texts() if texts is None else texts
    units = parse(record)
    if units is None:
        return ["The fault record does not parse. Open the page's fault screen once and try again."]
    out = []
    for unit, state, nrc, flags, codes in units:
        name = UNITS.get(unit, f"Unit {unit:02X}")
        words = STATES.get(state, state)
        if state in ("refused", "unreachable"):
            words += f" (NRC {nrc:02X} {NRC.get(nrc, 'other')})"
        if state == "read":
            if flags & 6:
                words = "incomplete reply: the codes below may not be all"
            elif not codes:
                words = "no fault codes"
            else:
                words = f"{len(codes)} fault code{'s' if len(codes) > 1 else ''}"
            if flags & 1:
                words += "; the unit has more than 64, only 64 are listed"
        out.append(f"{name} ({unit:02X}): {words}")
        for code, status, record_text in codes:
            text = texts.get((unit, code)) or record_text or "no description in the table"
            out.append(f"  {code:06X}  {status_words(status):<22} {text}")
    return out
