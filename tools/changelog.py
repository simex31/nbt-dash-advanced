# SPDX-License-Identifier: GPL-3.0-only
"""The version, date and notes of a release, from CHANGELOG.md (docs/BUILD.md, "Releases").

usage: git ls-remote --tags origin | python tools/changelog.py release COMMIT
           prints "<version> <date>" when the newest version in CHANGELOG.md is to be released from this commit, and
           nothing when another commit already has its tag; stops when it is lower than a released one
       python tools/changelog.py notes VERSION
           prints that version's section

A version's heading is "## 1.2.3 - 2026-12-28", newest first. "## Unreleased" may stand above them; it is not released.
"""
import datetime
import re
import sys
from pathlib import Path

CHANGELOG = Path(__file__).resolve().parents[1] / "CHANGELOG.md"
NUMBER = r"(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)"


def key(version):
    return tuple(int(n) for n in version.split("."))


def parse(text):
    """[(version, date, notes)], newest first; ValueError when something is wrong with the file"""
    found = []
    parts = re.split(r"^## (.*)$", text, flags=re.M)
    for at in range(1, len(parts), 2):
        heading, notes = parts[at].strip(), parts[at + 1].strip()
        if heading == "Unreleased" and at == 1:
            continue
        m = re.fullmatch(rf"({NUMBER}) - (\d{{4}}-\d\d-\d\d)", heading)
        if not m:
            raise ValueError(f'"## {heading}" is not "## 1.2.3 - 2026-12-28"')
        version, date = m[1], m[5]
        datetime.date.fromisoformat(date)
        if not notes:
            raise ValueError(f"{version} has no notes")
        if found and key(version) >= key(found[-1][0]):
            raise ValueError(f"{version} stands below {found[-1][0]}: the newest version comes first")
        found.append((version, date, notes))
    if not found:
        raise ValueError("no version")
    return found


def release(versions, tags, commit):
    """(version, date) to release from this commit, or None when it is out already. tags: git ls-remote's lines"""
    version, date, _ = versions[0]
    commits = {}
    for line in tags.splitlines():
        m = re.fullmatch(rf"(\w+)\s+refs/tags/v({NUMBER})(\^\{{\}})?", line.strip())
        if m:
            commits.setdefault(m[2], set()).add(m[1])
    if version in commits:   # the same commit again: a run that was started again
        return (version, date) if commit in commits[version] else None
    newest = max(commits, key=key, default=None)
    if newest and key(version) < key(newest):
        raise ValueError(f"{version} is lower than v{newest}, which is released already")
    return version, date


def main(argv):
    try:
        versions = parse(CHANGELOG.read_text(encoding="utf-8"))
        if len(argv) == 2 and argv[0] == "release":
            found = release(versions, sys.stdin.read(), argv[1])
            if found:
                print(*found)
        elif len(argv) == 2 and argv[0] == "notes":
            print(next(notes for version, _, notes in versions if version == argv[1]))
        else:
            print(__doc__, file=sys.stderr)
            return 2
    except StopIteration:
        print(f"CHANGELOG.md has no version {argv[1]}", file=sys.stderr)
        return 1
    except ValueError as e:
        print(f"CHANGELOG.md: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", newline="\n")
    sys.exit(main(sys.argv[1:]))
