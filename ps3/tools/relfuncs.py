#!/usr/bin/env python3
"""Writes the table of main.dol functions that the REL modules name (game/rel.c): relfuncs.py <symbols.txt> <relfuncs.txt> <out.c>"""
import sys

import layout

symbols, names, out = sys.argv[1:]
functions = {n: a for n, sec, a, _ in layout.symbols(symbols) if sec == ".text"}
with open(names) as f:
    used = sorted(f.read().split(), key=functions.get)
with open(out, "w", newline="\n") as f:
    f.write("typedef struct { unsigned address; void (*native)(void); } Function;\n")
    for name in used:
        f.write("extern void %s(void) __attribute__((weak));\n" % name)
    f.write("const Function ps3_rel_functions[] = {\n")
    for name in used:
        f.write("    { 0x%X, %s },\n" % (functions[name], name))
    f.write("};\nconst unsigned ps3_rel_function_count = %d;\n" % len(used))
