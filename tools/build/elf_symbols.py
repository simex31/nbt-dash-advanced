# SPDX-License-Identifier: GPL-3.0-only
# dynamic symbol names in Classic x86 ELF libraries
import struct

HMI_LIBS = ('libAppFramework.A.so', 'libCoreFramework.A.so')
RUNTIME_LIBS = ('libcpp-ne.so.4', 'libc.so.3')
# what the head unit's own programs (nbt_dash_reader, nbt_hud, nbt_reset) may need: what qcc 4.4.2 links them against,
# all on the head unit
PROGRAMS = ('nbt_dash_reader', 'nbt_hud', 'nbt_reset')
PROGRAM_LIBS = ('libc.so.3', 'libm.so.2', 'libcpp.so.4', 'libsocket.so.3')


def dynamic_symbols(data, kind=3):
    """kind: the ELF type, 3 a shared object, 2 a program"""
    if len(data) < 52 or data[:7] != b'\x7fELF\x01\x01\x01':
        raise ValueError('expected a 32-bit little-endian ELF file')
    if struct.unpack_from('<HH', data, 16) != (kind, 3):
        raise ValueError('expected an x86 shared object' if kind == 3 else 'expected an x86 program')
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
SHT_REL, SHT_NOBITS, SHT_INIT_ARRAY, SHT_PREINIT_ARRAY = 9, 8, 14, 16
DT_FINI, DT_FINI_ARRAYSZ, SHT_FINI_ARRAY = 13, 28, 15


def library_facts(data, kind=3):
    """what runs and what is needed when the library is loaded: its NEEDED names, its SONAME, the constructors that
    would run before any of its functions is called (.ctors / .init_array / .preinit_array entries, a DT_INIT or a
    DT_PREINIT_ARRAY), the destructors that would run when it is unloaded (.dtors / .fini_array entries or a DT_FINI),
    and its exports. Added by NBT Dash, 2026-12, after nbt-aacp's loader (src/idrive/aa_loader.c:
    "No constructors") and its check_plugin.c"""
    exports = dynamic_symbols(data, kind)[1]   # and the same checks of the header
    shoff, = struct.unpack_from('<I', data, 32)
    shnum, shstrndx = struct.unpack_from('<HH', data, 48)
    sections = [struct.unpack_from('<10I', data, shoff + i * 40) for i in range(shnum)]
    if shstrndx >= shnum:
        raise ValueError('invalid section name table')
    names_at = sections[shstrndx][4]

    def section_name(section):
        end = data.find(b'\0', names_at + section[0])
        return data[names_at + section[0]:end].decode('ascii', 'replace')

    # where the loader writes an address at load time: such a word reads 0 in the file and is still a constructor
    relocated = set()
    for section in sections:
        offset, size = section[4], section[5]
        if section[1] == SHT_REL:
            if offset + size > len(data) or size % 8:
                raise ValueError('invalid relocations')
            relocated.update(struct.unpack_from('<I', data, at)[0] for at in range(offset, offset + size, 8))
    constructors, destructors = [], []
    for section in sections:
        name, section_type = section_name(section), section[1]
        unload = section_type == SHT_FINI_ARRAY or name.startswith(('.fini_array', '.dtors'))
        array = section_type in (SHT_INIT_ARRAY, SHT_PREINIT_ARRAY, SHT_FINI_ARRAY) \
            or name.startswith(('.init_array', '.preinit_array', '.fini_array'))
        if (array or name.startswith(('.ctors', '.dtors'))) and section_type not in (SHT_REL, SHT_NOBITS):
            address, offset, size = section[3], section[4], section[5]
            if offset + size > len(data) or size % 4:
                raise ValueError('invalid ' + name)
            entries = struct.unpack_from('<%dI' % (size // 4), data, offset)
            # .ctors and .dtors have their -1 and 0 sentinels; an array section has none, so every word in it counts
            (destructors if unload else constructors).extend([name] * sum(1 for i, e in enumerate(entries)
                                         if array or e not in (0, 0xffffffff) or address + 4 * i in relocated))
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
        elif tag == DT_INIT_ARRAYSZ and value:
            constructors.append('DT_INIT_ARRAY')
        elif tag == DT_FINI:
            destructors.append('DT_FINI')
        elif tag == DT_FINI_ARRAYSZ and value:
            destructors.append('DT_FINI_ARRAY')
    return {'needed': needed, 'soname': soname, 'constructors': constructors, 'destructors': destructors,
            'exports': exports}


def check_program(program):
    """a program the head unit runs needs only libraries known to be there. Returns the list of problems"""
    extra = [n for n in library_facts(program.read_bytes(), kind=2)['needed'] if n not in PROGRAM_LIBS]
    if extra:
        return ['%s needs libraries the head unit may not have: %s' % (program.name, ', '.join(extra))]
    return []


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
    if facts['destructors']:
        problems.append('%s has code that runs when it is unloaded: %s'
                        % (library.name, ', '.join(sorted(set(facts['destructors'])))))
    extra = [n for n in facts['needed'] if n not in allowed]
    if extra:
        problems.append('%s needs libraries it was not linked against on purpose: %s' % (library.name, ', '.join(extra)))
    if entry not in facts['exports']:
        problems.append('%s does not export %s, so iDrive would not find the plugin' % (library.name, entry))
    return problems
