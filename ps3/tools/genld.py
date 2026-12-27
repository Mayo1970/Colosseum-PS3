#!/usr/bin/env python3
"""Writes the linker script part that places main.dol's data: genld.py <symbols.txt> <out.ld> <objects...>

Reports the data that no object defines, and the objects that do not fit before the next symbol.
"""
import collections
import json
import os
import struct
import sys

import layout


# The longest first: a section with pointers is .data.rel.NAME.
PREFIXES = (".data.rel.ro.local.", ".data.rel.ro.", ".data.rel.local.", ".data.rel.", ".rodata.", ".data.", ".bss.")


def sections(path):
    """(name, size) of an ELF64 big-endian object's sections."""
    with open(path, "rb") as f:
        b = f.read()
    shoff, = struct.unpack_from(">Q", b, 40)
    shnum, shstrndx = struct.unpack_from(">HH", b, 60)
    headers = [struct.unpack_from(">IIQQQQIIQQ", b, shoff + 64 * i) for i in range(shnum)]
    strings = headers[shstrndx][4]
    for h in headers:
        end = b.index(b"\0", strings + h[0])
        yield b[strings + h[0]:end].decode(), h[5]


def main():
    symbols_path, out, *objects = sys.argv[1:]
    placed = collections.defaultdict(list)
    for path in objects:
        for name, size in sections(path):
            for prefix in PREFIXES:
                if name.startswith(prefix) and size:
                    placed[name[len(prefix):]].append((name, size, path))
    data = sorted((a, n, s) for n, sec, a, s in layout.symbols(symbols_path) if sec in layout.DATA_SECTIONS)
    count = collections.Counter(n for _, n, _ in data)
    rows = []
    missing = []
    for address, name, size in data:
        if name in placed and count[name] == 1:
            rows.append((address, name, max(s for _, s, _ in placed[name])))
        elif not name.startswith("@"):
            missing.append(name)
    with open(out, "w") as f:
        last = None
        for i, (address, name, size) in enumerate(rows):
            limit = rows[i + 1][0] if i + 1 < len(rows) else layout.GC_END
            if address == last:
                print("same address: %s" % name)
            if address + size > limit:
                print("does not fit: %s is 0x%X bytes, 0x%X free: %s" % (name, size, limit - address,
                                                                       placed[name][0][2]))
                continue
            f.write(". = 0x%X;\n" % (address - layout.GC_START))
            for section, _, path in placed[name]:
                f.write("KEEP(%s(%s))\n" % (path, section))
            last = address
            if len({p for _, _, p in placed[name]}) > 1:
                print("defined twice: %s: %s" % (name, " ".join(p for _, _, p in placed[name])))
        f.write(". = 0x%X;\n" % (layout.GC_END - layout.GC_START))
    aliases = os.path.join(os.path.dirname(symbols_path), "data_aliases")
    with open(out + ".sym", "w") as f:
        for path in sorted(os.listdir(aliases)):
            for group in json.load(open(os.path.join(aliases, path))):
                for alias in group["aliases"]:
                    f.write("%s = %s + %d;\n" % (alias["name"], group["base"], alias["offset"]))
        f.write("GC_DATA_START = 0x%X;\n" % layout.to_ps3(layout.GC_START))
    with open(out + ".missing", "w") as f:
        f.write("\n".join(missing) + "\n")
    print("%d data symbols placed, %d in no object" % (len(rows), len(missing)))


main()
