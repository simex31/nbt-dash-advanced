# SPDX-License-Identifier: GPL-3.0-only
# dynamic symbol names in Classic x86 ELF libraries
import struct

HMI_LIBS = ('libAppFramework.A.so', 'libCoreFramework.A.so')
RUNTIME_LIBS = ('libcpp-ne.so.4', 'libc.so.3')


def dynamic_symbols(data):
    if len(data) < 52 or data[:7] != b'\x7fELF\x01\x01\x01':
        raise ValueError('expected a 32-bit little-endian ELF file')
    if struct.unpack_from('<HH', data, 16) != (3, 3):
        raise ValueError('expected an x86 shared object')
    shoff, = struct.unpack_from('<I', data, 32)
    shentsize, shnum = struct.unpack_from('<HH', data, 46)
    if not shoff or shentsize != 40 or shoff + shnum * 40 > len(data):
        raise ValueError('invalid section headers')
    sections = [struct.unpack_from('<10I', data, shoff + i * 40) for i in range(shnum)]
    tables = [section for section in sections if section[1] == 11]
    if len(tables) != 1:
        raise ValueError('expected one dynamic symbol table')
    _, _, _, _, offset, size, link, _, _, entsize = tables[0]
    if entsize != 16 or size % 16 or link >= shnum or offset + size > len(data):
        raise ValueError('invalid dynamic symbol table')
    _, kind, _, _, start, length, _, _, _, _ = sections[link]
    if kind != 3 or start + length > len(data):
        raise ValueError('invalid string table')
    strings = data[start:start + length]
    imports, exports = set(), set()
    for position in range(offset, offset + size, 16):
        name, _, _, info, other, section = struct.unpack_from('<IIIBBH', data, position)
        if not name or info >> 4 not in (1, 2):
            continue
        end = strings.find(b'\0', name)
        if end < 0 or section == 0xffff:
            raise ValueError('invalid dynamic symbol entry')
        symbol = strings[name:end].decode('ascii')
        if section == 0:
            imports.add(symbol)
        elif other & 3 in (0, 3):
            exports.add(symbol)
    return imports, exports


DT_NEEDED, DT_INIT, DT_SONAME, DT_INIT_ARRAY, DT_INIT_ARRAYSZ, DT_PREINIT_ARRAY = 1, 12, 14, 25, 27, 32
CONSTRUCTOR_SECTIONS = ('.ctors', '.init_array', '.preinit_array')


def library_facts(data):
    """what runs and what is needed when the library is loaded: its NEEDED names, its SONAME, the constructors that
    would run before any of its functions is called (.ctors / .init_array / .preinit_array entries, a DT_INIT or a
    DT_PREINIT_ARRAY), and its exports. Added by NBT Dash, 2026-12, after nbt-aacp's loader (src/idrive/aa_loader.c:
    "No constructors") and its check_plugin.c"""
    dynamic_symbols(data)   # the same checks of the header
    shoff, = struct.unpack_from('<I', data, 32)
    shnum, shstrndx = struct.unpack_from('<HH', data, 48)
    sections = [struct.unpack_from('<10I', data, shoff + i * 40) for i in range(shnum)]
    if shstrndx >= shnum:
        raise ValueError('invalid section name table')
    names_at = sections[shstrndx][4]

    def section_name(section):
        end = data.find(b'\0', names_at + section[0])
        return data[names_at + section[0]:end].decode('ascii', 'replace')

    constructors = []
    for section in sections:
        name = section_name(section)
        if name in CONSTRUCTOR_SECTIONS and section[1] != 8:   # NOBITS holds nothing
            offset, size = section[4], section[5]
            if offset + size > len(data) or size % 4:
                raise ValueError('invalid ' + name)
            entries = struct.unpack_from('<%dI' % (size // 4), data, offset)
            constructors += [name] * sum(1 for e in entries if e not in (0, 0xffffffff))
    dynamics = [s for s in sections if s[1] == 6]
    if len(dynamics) != 1:
        raise ValueError('expected one dynamic section')
    _, _, _, _, offset, size, link, _, _, _ = dynamics[0]
    if link >= shnum or offset + size > len(data):
        raise ValueError('invalid dynamic section')
    strings = sections[link]
    needed, soname = [], None
    for position in range(offset, offset + size - 7, 8):
        tag, value = struct.unpack_from('<iI', data, position)
        if tag == 0:
            break
        if tag in (DT_NEEDED, DT_SONAME):
            start = strings[4] + value
            text = data[start:data.find(b'\0', start)].decode('ascii', 'replace')
            if tag == DT_NEEDED:
                needed.append(text)
            else:
                soname = text
        elif tag == DT_INIT:
            constructors.append('DT_INIT')
        elif tag == DT_PREINIT_ARRAY:
            constructors.append('DT_PREINIT_ARRAY')
    return {'needed': needed, 'soname': soname, 'constructors': constructors, 'exports': dynamic_symbols(data)[1]}


def check_plugin(library, providers, entry='pluginAppInfo'):
    """an iDrive plugin that iDrive can load without running any of our code before the startup guard: no
    constructors (they would run inside iDrive's dlopen, before create() asks the guard, and with -nostdlib they
    would not even run, leaving their objects empty), no library beyond the ones linked on purpose, and the entry
    iDrive looks up. Returns the list of problems"""
    facts = library_facts(library.read_bytes())
    allowed = set()
    for path in providers:
        allowed.add(path.name)
        soname = library_facts(path.read_bytes())['soname'] if path.is_file() else None
        if soname:
            allowed.add(soname)
    problems = []
    if facts['constructors']:
        problems.append('%s has code that runs when it is loaded, before the startup guard: %s'
                        % (library.name, ', '.join(sorted(set(facts['constructors'])))))
    extra = [n for n in facts['needed'] if n not in allowed]
    if extra:
        problems.append('%s needs libraries it was not linked against on purpose: %s' % (library.name, ', '.join(extra)))
    if entry not in facts['exports']:
        problems.append('%s does not export %s, so iDrive would not find the plugin' % (library.name, entry))
    return problems
