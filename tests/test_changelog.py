# SPDX-License-Identifier: GPL-3.0-only
"""PC tests of the release version (tools/changelog.py), and that the repository's CHANGELOG.md can be released.
Run from the repository root: python3 -B tests/test_changelog.py"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import changelog  # noqa: E402

TWO = "# Changelog\n\n## 0.10.0 - 2026-12-30\n\n- new\n\n### Part\n\n- more\n\n## 0.9.1 - 2026-12-28\n\n- old\n"


class ChangelogTests(unittest.TestCase):
    def test_the_repositorys_own_file(self):
        self.assertTrue(changelog.parse(changelog.CHANGELOG.read_text(encoding="utf-8")))

    def test_versions_dates_and_notes(self):
        self.assertEqual(changelog.parse(TWO), [("0.10.0", "2026-12-30", "- new\n\n### Part\n\n- more"),
                                                ("0.9.1", "2026-12-28", "- old")])

    def test_unreleased_is_left_out(self):
        text = TWO.replace("## 0.10.0", "## Unreleased\n\n- soon\n\n## 0.10.0")
        self.assertEqual(changelog.parse(text), changelog.parse(TWO))

    def test_mistakes_stop(self):
        for bad in ("# Changelog\n", "## Unreleased\n\n- x\n", "## 0.1 - 2026-12-28\n\n- x\n", "## 0.1.0\n\n- x\n",
                    "## v0.1.0 - 2026-12-28\n\n- x\n", "## 0.1.0 - 2026-13-28\n\n- x\n", "## 0.1.0 - 2026-12-28\n",
                    "## 0.1.0 - 2026-12-28\n\n- x\n\n## 0.2.0 - 2026-12-28\n\n- x\n",
                    "## 0.1.0 - 2026-12-28\n\n- x\n\n## Unreleased\n\n- x\n"):
            with self.assertRaises(ValueError, msg=bad):
                changelog.parse(bad)

    def test_what_is_released(self):
        versions, new = changelog.parse(TWO), ("0.10.0", "2026-12-30")
        go = lambda tags: changelog.release(versions, tags, "aaa")
        self.assertEqual(go(""), new)
        self.assertEqual(go("bbb\trefs/tags/v0.9.1\nbbb\trefs/tags/toolchain\nbbb\trefs/tags/v1.0.0-test\n"), new)
        self.assertEqual(go("aaa\trefs/tags/v0.10.0\n"), new)   # the same run again
        self.assertEqual(go("eee\trefs/tags/v0.10.0\naaa\trefs/tags/v0.10.0^{}\n"), new)
        self.assertIsNone(go("bbb\trefs/tags/v0.10.0\n"))
        with self.assertRaises(ValueError):
            go("bbb\trefs/tags/v0.11.0\n")


if __name__ == "__main__":
    unittest.main()
