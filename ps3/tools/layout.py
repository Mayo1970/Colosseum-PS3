"""Where the port puts main.dol's data: the GameCube address minus GC_DELTA, so every distance between objects stays."""
import re

GC_START = 0x802663A0  # .rodata
GC_END = 0x8047E740    # end of .sbss2
GC_DELTA = 0x70060000  # GC_START lands at 0x102063A0, 2 MB after the port's own .rodata
DATA_SECTIONS = (".rodata", ".data", ".bss", ".sdata", ".sbss", ".sdata2", ".sbss2")
# The battle scripts and their tables: byte arrays with unaligned pointers in them.
SCRIPTS = range(0x80375938, 0x80379F5C)
LINE = re.compile(r"(\S+) = (\.\w+):0x([0-9A-F]+);(?:.*size:0x([0-9A-F]+))?")


def symbols(path):
    """(name, section, address, size) for every line of symbols.txt."""
    with open(path, encoding="utf-8") as f:
        for line in f:
            m = LINE.match(line)
            if m:
                yield m[1], m[2], int(m[3], 16), int(m[4] or "0", 16)


def to_ps3(address):
    return address - GC_DELTA if GC_START <= address < GC_END else address
