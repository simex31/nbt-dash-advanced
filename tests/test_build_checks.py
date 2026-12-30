# SPDX-License-Identifier: GPL-3.0-only
"""PC tests of the head-unit build's plugin check (tools/build/elf_symbols.py check_plugin) on small 32-bit x86 ELF
files made here, as the QNX toolchain would lay them out. Run from the repository root:
python3 -B tests/test_build_checks.py"""
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/build"))
import elf_symbols  # noqa: E402


def make_elf(exports=(), imports=(), needed=(), soname=None, ctors=None, init_array=None, dt_init=False,
             fini_array=None, kind_of_file=3):
    """an x86 shared object with .dynsym, .dynstr, .dynamic, optional .ctors / .init_array, and .shstrtab"""
    dynstr = bytearray(b"\0")

    def string(text):
        at = len(dynstr)
        dynstr.extend(text.encode() + b"\0")
        return at

    symbols = struct.pack("<IIIBBH", 0, 0, 0, 0, 0, 0)
    for name in exports:
        symbols += struct.pack("<IIIBBH", string(name), 0x1000, 20, (1 << 4) | 1, 0, 5)   # global object in a section
    for name in imports:
        symbols += struct.pack("<IIIBBH", string(name), 0, 0, (1 << 4) | 2, 0, 0)       # global function, undefined
    dynamic = b""
    for name in needed:
        dynamic += struct.pack("<iI", elf_symbols.DT_NEEDED, string(name))
    if soname:
        dynamic += struct.pack("<iI", elf_symbols.DT_SONAME, string(soname))
    if dt_init:
        dynamic += struct.pack("<iI", elf_symbols.DT_INIT, 0x1200)
    dynamic += struct.pack("<iI", 0, 0)
    bodies = [(".dynsym", 11, bytes(symbols), 2, 16), (".dynstr", 3, bytes(dynstr), 0, 0), (".dynamic", 6, dynamic, 2, 8)]
    if ctors is not None:
        bodies.append((".ctors", 1, struct.pack("<%dI" % len(ctors), *ctors), 0, 0))
    if init_array is not None:
        bodies.append((".init_array", 14, struct.pack("<%dI" % len(init_array), *init_array), 0, 0))
    if fini_array is not None:
        bodies.append((".fini_array", 15, struct.pack("<%dI" % len(fini_array), *fini_array), 0, 0))
    shstr = bytearray(b"\0")
    name_at = {}
    for name, *_ in bodies + [(".shstrtab",)]:
        name_at[name] = len(shstr)
        shstr.extend(name.encode() + b"\0")
    bodies.append((".shstrtab", 3, bytes(shstr), 0, 0))
    out = bytearray(52)
    headers = [struct.pack("<10I", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)]
    for name, kind, body, link, entsize in bodies:
        offset = len(out)
        out.extend(body)
        while len(out) % 4:
            out.append(0)
        headers.append(struct.pack("<10I", name_at[name], kind, 0, 0, offset, len(body), link, 0, 4, entsize))
    shoff = len(out)
    for h in headers:
        out.extend(h)
    out[0:16] = b"\x7fELF\x01\x01\x01" + bytes(9)
    struct.pack_into("<HHIIIIIHHHHHH", out, 16, kind_of_file, 3, 1, 0, 0, shoff, 0, 52, 32, 0, 40, len(headers), len(headers) - 1)
    return bytes(out)


class PluginCheck(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)
        self.providers = []
        for name, soname in (("libAppFramework.A.so", "libAppFramework.so.1"), ("libc.so.3", "libc.so.3")):
            path = self.dir / name
            path.write_bytes(make_elf(exports=("memcpy",), soname=soname))
            self.providers.append(path)

    def tearDown(self):
        self.tmp.cleanup()

    def check(self, **kwargs):
        library = self.dir / "libNbtDash.so"
        library.write_bytes(make_elf(**kwargs))
        return elf_symbols.check_plugin(library, self.providers)

    def test_a_plain_plugin_passes(self):
        self.assertEqual(self.check(exports=("pluginAppInfo",), imports=("memcpy",),
                                    needed=("libAppFramework.so.1", "libc.so.3"), ctors=[0xffffffff, 0]), [])
        facts = elf_symbols.library_facts((self.dir / "libNbtDash.so").read_bytes())
        self.assertEqual(facts["needed"], ["libAppFramework.so.1", "libc.so.3"])
        self.assertIn("pluginAppInfo", facts["exports"])

    def test_constructors_are_refused(self):
        self.assertTrue(any(".ctors" in p for p in self.check(exports=("pluginAppInfo",), ctors=[0xffffffff, 0x1100, 0])))
        self.assertTrue(any(".init_array" in p for p in self.check(exports=("pluginAppInfo",), init_array=[0x1100])))
        self.assertTrue(any("DT_INIT" in p for p in self.check(exports=("pluginAppInfo",), dt_init=True)))
        # an array entry that only a relocation fills reads 0 in the file
        self.assertTrue(any(".init_array" in p for p in self.check(exports=("pluginAppInfo",), init_array=[0])))

    def test_destructors_are_refused(self):
        self.assertTrue(any(".fini_array" in p for p in self.check(exports=("pluginAppInfo",), fini_array=[0x1100])))

    def test_a_program_needs_only_libraries_the_head_unit_has(self):
        program = self.dir / "nbt_reset"
        program.write_bytes(make_elf(needed=("libsocket.so.3", "libc.so.3"), ctors=[0xffffffff, 0x1100, 0],
                                     kind_of_file=2))
        self.assertEqual(elf_symbols.check_program(program), [])          # a program's constructors are its own
        program.write_bytes(make_elf(needed=("libstdc++.so.6",), kind_of_file=2))
        self.assertIn("libstdc++.so.6", elf_symbols.check_program(program)[0])

    def test_an_unexpected_library_is_refused(self):
        problems = self.check(exports=("pluginAppInfo",), needed=("libc.so.3", "libstdc++.so.6"))
        self.assertTrue(any("libstdc++.so.6" in p for p in problems), problems)

    def test_the_entry_must_be_exported(self):
        self.assertTrue(any("pluginAppInfo" in p for p in self.check(exports=("somethingElse",))))


if __name__ == "__main__":
    unittest.main(verbosity=1)
