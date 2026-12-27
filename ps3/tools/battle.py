#!/usr/bin/env python3
"""Compiles a typed battle script (tools/compile_battle_scripts.py) with its addresses in the port's layout."""
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
import compile_battle_scripts as battle
import layout

assembler, source, output = sys.argv[1:]
address = battle.Compiler.address


def relocated(self, value, *args):
    expression, relocation, edge = address(self, value, *args)
    if not relocation and expression.isdigit():
        expression = str(layout.to_ps3(int(expression)))
    return expression, relocation, edge


battle.Compiler.address = relocated
os.chdir(ROOT)
compiler, _ = battle.load_source(Path("ps3") / source, Path("config/GC6E01/symbols.txt"))
text, _ = compiler.assembly(Path(source).name)
# One section per script, as -fdata-sections does for C.
lines = []
for line in text.splitlines():
    if line.startswith(".global "):
        lines.append('.section .data.%s,"aw",@progbits' % line.split()[1])
    lines.append(line)
os.makedirs(ROOT / "ps3" / os.path.dirname(output), exist_ok=True)
subprocess.run([assembler, "-a64", "-o", str(ROOT / "ps3" / output), "-"], input="\n".join(lines) + "\n", text=True,
               check=True)
