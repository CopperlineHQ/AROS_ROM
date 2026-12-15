# Copyright (C) 2026, The AROS Development Team. All rights reserved.
"""Build the read-only HIDD dispatch catalog from the linked ROM's classes.

The runtime verifies both the class descriptor and its real superclass
before using a catalog entry. Anything outside the ROM, unresolved class
chains, and classes with incompatible method bases use the normal builder.
"""

from collections import defaultdict, namedtuple, OrderedDict
from functools import lru_cache
from pathlib import Path
import re
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory


Class = namedtuple('Class', 'descriptor parent identity')


class Rom:
    def __init__(self, banks):
        self.banks = banks

    def locate(self, address):
        for section, (base, data) in self.banks.items():
            if base <= address < base + len(data):
                return section, address - base
        raise ValueError(f'{address:#x} is outside the ROM')

    def unpack(self, fmt, address):
        section, offset = self.locate(address)
        return struct.unpack_from(fmt, self.banks[section][1], offset)

    @lru_cache(maxsize=None)
    def string(self, address):
        if not address:
            return ''
        section, offset = self.locate(address)
        data = self.banks[section][1]
        end = data.index(0, offset, min(offset + 256, len(data)))
        return data[offset:end].decode('ascii')

    def interfaces(self, address):
        for index in range(16):
            table, ident, _ = self.unpack('>III', address + index * 12)
            if not table:
                return
            overrides = {}
            for i in range(256):
                function, slot = self.unpack('>II', table + 8 * i)
                if not function:
                    break
                self.locate(function)
                if slot >= 256:
                    raise ValueError('method slot outside the supported ROM table')
                overrides[slot] = function
            else:
                raise ValueError('unterminated method list')
            yield self.string(ident), ident, overrides
        raise ValueError('unterminated interface list')


def catalog(rom, symbols):
    classes = []
    by_identity = defaultdict(list)
    descriptors = {key.split('.')[0]: value[0] for key, value in symbols.items()
                   if re.fullmatch(r'\w+_ifdescr\.\d+', key)}
    for key, (address, _) in symbols.items():
        if re.fullmatch(r'\w+_class\.\d+', key):
            try:
                desc, parent, identity = rom.unpack('>III', address)
                name = key.split('.')[0][:-len('_class')]
                if descriptors.get(name + '_ifdescr') != desc:
                    continue
                item = Class(desc, rom.string(parent), rom.string(identity))
            except (ValueError, struct.error):
                continue
            classes.append(item)
            by_identity[item.identity].append(item)

    root_identity = next(ptr for item in classes
                         for name, ptr, _ in rom.interfaces(item.descriptor) if name == 'Root')
    root = {'Root': (root_identity, tuple((symbols[key][0], 0) if key else (0, 0)
                      for key in ('root_new', 'root_dispose', None, 'root_get')))}

    def resolve(item, chain=()):
        if item in chain:
            raise ValueError('circular class dependency')
        if item.parent == 'rootclass':
            inherited = root
            parent_descriptor = 0
        elif item.parent and len(by_identity[item.parent]) == 1:
            parent = by_identity[item.parent][0]
            _, inherited = resolve(parent, chain + (item,))
            parent_descriptor = parent.descriptor
        else:
            raise ValueError('unresolved superclass')

        table = OrderedDict((name, (ptr, [(func, depth + 1) if func else (0, 0)
                                        for func, depth in slots]))
                            for name, (ptr, slots) in inherited.items())
        for name, ptr, overrides in rom.interfaces(item.descriptor):
            ident, slots = table.setdefault(name, (ptr, []))
            slots.extend([(0, 0)] * (max(overrides, default=0) + 1 - len(slots)))
            for slot, function in overrides.items():
                slots[slot] = function, 0
        if len(table) > len(inherited) + 1:
            raise ValueError('more than one new HIDD interface')
        return parent_descriptor, table

    records = OrderedDict()
    for item in classes:
        try:
            parent, table = resolve(item)
        except (ValueError, struct.error):
            continue
        methods = []
        interfaces = bytearray()
        for ident, slots in table.values():
            interfaces.extend(struct.pack('>IHH', ident, len(slots), len(methods)))
            methods.extend(slots)
        if any(depth >= 5 for _, depth in methods):
            continue
        records[item.descriptor, parent] = (interfaces, methods, len(table))

    header = bytearray(struct.pack('>II', 0x48494444, len(records)))
    offset = 8 + 20 * len(records)
    body = bytearray()
    for (desc, parent), (interfaces, methods, count) in records.items():
        start = offset + len(body)
        header.extend(struct.pack('>IIIIHH', desc, parent, start, start + len(interfaces), count, len(methods)))
        body.extend(interfaces)
        for function, _ in methods:
            body.extend(struct.pack('>I', function))
        body.extend(depth * 4 for _, depth in methods)
        body.extend(bytes((-len(body)) % 4))
    return len(records), header + body


def main(nm, objcopy, source, output):
    listing = subprocess.check_output([nm, '-S', '--defined-only', source]).decode('ascii')
    symbols = OrderedDict((row[3], (int(row[0], 16), int(row[1], 16)))
                          for row in map(str.split, listing.splitlines()) if len(row) == 4)
    address, capacity = symbols['aros_hidd_dispatch_data']
    with TemporaryDirectory() as workdir:
        temp = Path(workdir)
        bank_files = {name: temp / name[1:] for name in ('.rom', '.ext')}
        subprocess.run([objcopy, '--dump-section', f'.rom={bank_files[".rom"]}', '--dump-section',
                        f'.ext={bank_files[".ext"]}', source, str(temp / 'original.elf')], check=True)
        rom = Rom({name: (base, bank_files[name].read_bytes())
                   for name, base in (('.rom', 0xF80000), ('.ext', 0xE00000))})
        count, data = catalog(rom, symbols)
        section, offset = rom.locate(address)
        if len(data) > capacity:
            raise ValueError(f'HIDD dispatch catalog needs {len(data)} bytes, reserved {capacity}')
        bank = bytearray(rom.banks[section][1])
        if bank[offset:offset + capacity] != bytes(capacity):
            raise ValueError('HIDD dispatch reservation is missing or already filled')
        bank[offset:offset + len(data)] = data
        bank_files[section].write_bytes(bank)
        subprocess.run([objcopy, '--update-section', f'{section}={bank_files[section]}', source, output], check=True)
        print(f'HIDD dispatch: {count} ROM classes, {len(data)} bytes')


if __name__ == '__main__':
    main(*sys.argv[1:])
