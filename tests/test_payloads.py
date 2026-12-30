# SPDX-License-Identifier: GPL-3.0-only
"""The installer's checks on what both apps install: each app's manifest, and each built payload when there is one
(build/<app>/payload, as in CI's installer job). Run from the repository root: python3 -B tests/test_payloads.py"""
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "installer"))
import nbtdash  # noqa: E402


class Payloads(unittest.TestCase):
    def apart(self, manifests):
        """two apps in one head unit: neither takes the other's name or connector id"""
        (first, first_ids), (second, second_ids) = (nbtdash.manifest_keys(m.decode("latin1")) for m in manifests)
        self.assertNotEqual(first, second)
        self.assertFalse(first_ids & second_ids)

    def test_the_apps_manifests_do_not_clash(self):
        self.apart([(ROOT / "apps" / a.key / "page" / (a.folder + ".manifest")).read_bytes()
                    for a in nbtdash.APPS.values()])

    def test_the_built_payloads_install_side_by_side(self):
        if not all((a.payload / "payload.json").is_file() for a in nbtdash.APPS.values()):
            self.skipTest("the apps are not built here")
        manifests = []
        for app in nbtdash.APPS.values():
            files = nbtdash.load_payload(app.payload)
            self.assertIn(f"lib{app.folder}.so", files)
            self.assertIn(nbtdash.RESET, files)
            manifests.append(files[app.folder + ".manifest"][0])
        self.apart(manifests)


if __name__ == "__main__":
    unittest.main(verbosity=1)
