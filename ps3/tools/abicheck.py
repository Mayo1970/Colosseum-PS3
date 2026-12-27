#!/usr/bin/env python3
"""Finds calls that work on the GameCube but not under the PS3's ABI: abicheck.py <folder with .abi files> [<calls.txt>]

calls.txt gets the functions that the plugin must adapt (-fplugin-arg-ptr32-calls): build with it empty first.

The GameCube counts integer and float arguments apart, ELFv1 by position. CodeWarrior also lets a declaration differ
from the definition, so each call is compared with what the function takes (the plugin's log, tools/ptr32)."""
import collections
import os
import re
import sys

definitions = {}
calls = collections.defaultdict(set)
for root in sys.argv[1:2]:
    for folder, _, files in os.walk(root):
        for name in files:
            if name.endswith(".abi"):
                with open(os.path.join(folder, name)) as f:
                    for line in f:
                        w = line.rstrip("\n").split(" ")
                        if w[0] == "D":
                            definitions[w[1]] = (w[2], w[3])
                        elif w[0] == "C":
                            calls[w[2]].add((w[1], w[3], w[4]))


def layout(args):
    """(kind, register) per argument: integers in the GPR of their position, floats in the next FPR."""
    out = []
    floats = 0
    for i, k in enumerate(args):
        if k in "fd":
            out.append(("f", floats))
            floats += 1
        else:
            out.append((k, i))
    return out


found = collections.defaultdict(list)
for callee, uses in sorted(calls.items()):
    if callee not in definitions:
        continue
    result, params = definitions[callee]
    for caller, used, args in sorted(uses):
        where = "%s -> %s: call %s%s, function %s%s" % (caller, callee, used, args, result, params)
        if params.endswith("."):
            continue
        got, want = layout(args.rstrip(".")), layout(params)
        ints_got = [r for k, r in got if k != "f"]
        ints_want = [r for k, r in want if k != "f"]
        if "l" in params and args.rstrip(".") != params or "l" in args and args.rstrip(".") != params:
            found["64-bit"].append(where)
        elif len(ints_got) < len(ints_want) or len(got) - len(ints_got) < len(want) - len(ints_want):
            found["missing"].append(where)
        elif ints_got[:len(ints_want)] != ints_want:
            found["order"].append(where)
        if used != "v" and used != result:
            found["result"].append(where)
for kind in ("order", "64-bit", "result", "missing"):
    print("== %s: %d" % (kind, len(found[kind])))
    print("\n".join(found[kind]))
if len(sys.argv) > 2:
    callees = {kind: {w.split(" -> ")[1].split(":")[0] for w in found[kind]} for kind in found}
    returns = {name: "f" for name in calls if definitions.get(name, "-")[0] == "f"
               and any(used == "v" for _, used, _ in calls[name])}
    for w in found["result"]:
        name, call, function = re.match(r"\S+ -> (\S+): call (.)\S*, function (.)", w).groups()
        if function == "v" and call in "if":
            returns[name] = "f" if call == "f" else returns.get(name, "i")
    with open(sys.argv[2], "w", newline="\n") as f:
        for name in sorted(callees["order"] | callees["missing"] | set(returns)):
            params = definitions[name][1] if name in callees["order"] | callees["missing"] else "-"
            if set(params) <= set("if-"):
                f.write("%s %s %s\n" % (name, params, returns.get(name, "-")))
