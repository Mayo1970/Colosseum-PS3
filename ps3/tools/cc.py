#!/usr/bin/env python3
"""Compiles one decompiled source with ppu-gcc: cc.py <gcc> <out.o> <src> <gcc flags...>

CodeWarrior accepts what GCC rejects: conflicting declarations of one symbol, "asm" functions, __declspec. The
preprocessed source is rewritten here, so the decompiled files keep their matching form.
"""
import os
import re
import subprocess
import sys

import layout

TOKEN = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|[A-Za-z_]\w*|\.?\d(?:[eEpP][+-]|[\w.])*|\s+|->|.', re.S)
CONFLICT = re.compile(r"^[^:\n]*:(\d+):(\d+): error: (?:conflicting types for|conflicting type qualifiers for|"
                      r"incompatible implicit declaration of function|redeclaration of|"
                      r"static declaration of|non-static declaration of) [â€˜'](\w+)[â€™']", re.M)
INLINE = re.compile(r"^inline\b[^;{}()=]*?\b(\w+)\s*\([^;{}]*\)\s*\{", re.M)
PIPE_WRITE = re.compile(r"\*\s*\(\s*volatile\s+(\w+)\s*\*\s*\)\s*0xCC008000\s*=\s*([^;]+);")
# The same address behind a macro, as a union: "(*(volatile PPCWGPipe*)0xCC008000).s16 = x".
PIPE_UNION = re.compile(r"\(\s*\*\s*\(\s*volatile\s+\w+\s*\*\s*\)\s*0xCC008000\s*\)(?=\s*\.)")
ADDRESS = re.compile(r"0x[0-9A-Fa-f]{8}\b")
ARGUMENTS = re.compile(r"^[^:\n]*:(\d+):(\d+): error: too (?:many|few) arguments to function [‘'](\w+)[’']", re.M)
SYMBOLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../config/GC6E01/symbols.txt")
CALLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../calls.txt")
MAX_PASSES = 40
SCRATCH_CLEAR = re.compile(r"memset\(\(void\*\)\s*0x8000180\d, 0, 0x\w+\);")
# CodeWarrior's intrinsics; ps3_game.h has them under these names.
INTRINSICS = ("__frsqrte", "__fabs", "__fabsf", "__cntlzw", "__abs")
# Functions that a source with C++ names defines or calls without CodeWarrior's mangling.
MANGLED = {"_toolentryAlloc": "_toolentryAlloc__FUl", "_msgctrlMakeDigit": "_msgctrlMakeDigit__FPUslUll"}
INT_WORDS = ("signed", "unsigned", "long", "int")


def tokens(text):
    return TOKEN.findall(text)


def match(tok, i, opening, closing):
    depth = 0
    for j in range(i, len(tok)):
        if tok[j] == opening:
            depth += 1
        elif tok[j] == closing:
            depth -= 1
            if depth == 0:
                return j
    raise SystemExit("cc.py: unbalanced %s" % opening)


def skip_space(tok, i, step=1):
    while 0 <= i < len(tok) and tok[i].isspace():
        i += step
    return i


def statement_start(tok, i):
    j = i - 1
    while j >= 0 and tok[j] not in (";", "{", "}"):
        j -= 1
    return skip_space(tok, j + 1)


def rewrite(tok, cplusplus):
    """CodeWarrior syntax: __declspec, asm functions (declared only: the port defines them), 32-bit long."""
    out = []
    asm_functions = []
    i = 0
    depth = 0
    while i < len(tok):
        t = tok[i]
        if t == "__declspec":
            i = match(tok, skip_space(tok, i + 1), "(", ")") + 1
            continue
        if t == "__attribute__":
            # The port's linker script places the data; GCC takes no section on a local extern.
            end = match(tok, skip_space(tok, i + 1), "(", ")")
            if "section" in tok[i:end]:
                i = end + 1
                continue
        if t == "extern" and not cplusplus and tok[skip_space(tok, i + 1)] == '"C"':
            i = skip_space(tok, i + 1) + 1
            if tok[skip_space(tok, i)] == "{":
                i = skip_space(tok, i)
                tok[match(tok, i, "{", "}")] = ""
                i += 1
            else:
                out.append("extern")
            continue
        if t == ":" and depth == 0 and ADDRESS.match("".join(tok[i + 1:i + 6]).strip(" (")):
            # "extern T name : address;" binds a variable to an address; the port defines the ones the game uses.
            while tok[i] != ";":
                i += 1
            continue
        if t == "GXWGFifo" and "." == tok[i + 1] and tok[skip_space(tok, i + 3)] == "=":
            j = i
            while tok[j] != ";":
                j += 1
            value = "".join(tok[skip_space(tok, i + 3) + 1:j]).strip()
            out.append("__GXPut_%s(%s)" % (tok[i + 2], value))
            i = j
            continue
        if t == "__builtin_va_info":
            end = match(tok, i, "(", ")")
            if depth:
                out.append("({ __builtin_va_list v__; __builtin_va_start(v__, 0); "
                           "((__Ps3Va*) %s)->args = (char*) v__; })" % "".join(tok[i + 1:end + 1]))
                i = end + 1
            else:
                while out and out[-1] not in (";", "}"):
                    out.pop()
                i = skip_space(tok, end + 1) + 1
            continue
        if t in INTRINSICS and depth and tok[skip_space(tok, i + 1)] == "(":
            p = tok[skip_space(tok, i - 1, -1)]
            if p == "return" or not re.match(r"\w|\*$", p) or p == "*" and "extern" not in tok[statement_start(tok, i):i]:
                t = "__ps3" + t[1:]
        if t == "0x800000F8":
            t = "(&__OSBusClock)"
        if t == "asm" and depth == 0:
            j = i
            while tok[j] not in ("{", ";"):
                j += 1
            head = "".join(tok[i + 1:j]).strip()
            head = re.sub(r"\b(static|inline|register)\b", "", head)
            if tok[j] == "{":
                asm_functions.append(re.search(r"(\w+)\s*\(", head).group(1))
                j = match(tok, j, "{", "}")
            while out and (out[-1].isspace() or out[-1] in ("static", "inline", "extern")):
                out.pop()
            out.append("\n" + head + ";")
            i = j + 1
            continue
        if t in INT_WORDS:
            j = i
            words = []
            while j < len(tok) and (tok[j] in INT_WORDS or tok[j].isspace()):
                if not tok[j].isspace():
                    words.append(tok[j])
                    last = j
                j += 1
            if words.count("long") == 1 and tok[j] != "double":
                words.remove("long")
                if "int" not in words:
                    words.append("int")
            out.append(" ".join(words))
            i = last + 1
            continue
        if t == "{":
            depth += 1
        elif t == "}":
            depth -= 1
        out.append(t)
        i += 1
    return out, asm_functions


def rename(tok, index, name, serial):
    """Gives the declaration at tok[index] and its uses a name of their own, linked to the same symbol."""
    new = "%s__d%d" % (name, serial)
    name_in_asm = re.sub(r"(__d\d+)+$", "", name)
    label = ' __asm__("%s")' % name_in_asm
    end = len(tok)
    depth = 0
    for j in range(index, len(tok)):
        if tok[j] == "{":
            depth += 1
        elif tok[j] == "}":
            depth -= 1
            if depth < 0:
                end = j
                break
    after = skip_space(tok, index + 1)
    is_function = after < len(tok) and tok[after] == "("
    if is_function:
        close = match(tok, after, "(", ")")
        while tok[skip_space(tok, close + 1)] == "(":
            close = match(tok, skip_space(tok, close + 1), "(", ")")
    else:
        close = index
        while tok[skip_space(tok, close + 1)] == "[":
            close = match(tok, skip_space(tok, close + 1), "[", "]")
    for j in range(index, end):
        if tok[j] == name:
            p = skip_space(tok, j - 1, -1)
            if tok[p] not in (".", "->"):
                tok[j] = new
    body = skip_space(tok, close + 1)
    start = statement_start(tok, index)
    storage = tok[start:index]
    if tok[body] == "{" or (not is_function and tok[body] == "=" and "extern" not in storage):
        # A definition takes the symbol's name from a declaration before it.
        proto = "".join(tok[start:close + 1])
        if "static" in storage:
            return
        proto = re.sub(r"\binline\b", "", proto)
        tok[start] = ("" if is_function else "extern ") + proto + label + ";\n" + tok[start]
    else:
        tok[close] += label


def unprototyped(tok, call, name):
    """The last declaration "name()" in scope at tok[call]: an earlier prototype gives it its parameters in GCC."""
    depth = 0
    for j in range(call - 1, 0, -1):
        if tok[j] == "}":
            depth += 1
        elif tok[j] == "{":
            depth = max(depth - 1, 0)
        elif tok[j] == name and depth == 0:
            i = skip_space(tok, j + 1)
            if tok[i] == "(" and tok[skip_space(tok, i + 1)] == ")":
                i = skip_space(tok, skip_space(tok, i + 1) + 1)
                if tok[i] == ";" and "extern" in tok[statement_start(tok, j):j]:
                    return j
    return None


def load_fixes():
    """ps3/fixes.txt: "function: old => new" lines, replaced in that function's preprocessed body.

    "function: @port" drops the body: the port has its own."""
    fixes = {}
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "fixes.txt"), encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\n")
            if line and not line.startswith("#"):
                name, change = line.split(": ", 1)
                fixes.setdefault(name, []).append(change.split(" => ", 1))
    return fixes


def apply_fixes(text):
    for name, changes in load_fixes().items():
        if name not in text:
            continue
        m = re.search(r"^[\w \t*]*\b%s\s*\([^;{}]*\)\s*(?:[^{}()]*;\s*)?\{" % name, text, re.M)
        if m is None:
            continue
        tok = tokens(text[m.end() - 1:])
        body = "".join(tok[:match(tok, 0, "{", "}") + 1])
        if changes[0][0] == "@port":
            text = text[:m.end() - 1].rstrip() + ";" + text[m.end() - 1 + len(body):]
            continue
        fixed = body
        for old, new in changes:
            if old not in fixed:
                raise SystemExit("cc.py: %s: fix not found: %s" % (name, old))
            fixed = fixed.replace(old, new)
        text = text[:m.end() - 1] + fixed + text[m.end() - 1 + len(body):]
    return text


def game_data(text):
    """main.dol's data for the port: battle scripts hold raw addresses; "function + offset" is not an address.

    The second kind is a number in a script or an entry of a CodeWarrior jump table, and GCC makes its own tables."""
    functions = {n: a for n, sec, a, _ in layout.symbols(SYMBOLS) if sec == ".text"}

    def number(m):
        address = functions.get(m[1])
        return m[0] if address is None else "(u8*) 0x%Xu" % (address + int(m[2], 0))

    def move(data):
        i = 0
        while i + 4 <= len(data):
            value = int.from_bytes(data[i:i + 4], "big")
            moved = layout.to_ps3(value)
            data[i:i + 4] = moved.to_bytes(4, "big")
            i += 4 if moved != value else 1
        return data

    def script(m):
        if int(m[2], 16) not in layout.SCRIPTS:
            return m[0]
        data = move(bytearray(int(x, 0) & 255 for x in m[4].split(",") if x.strip()))
        return m[1] + m[3] + ",".join(map(str, data)) + "}"

    # The same bytes as words: an address can lie across two of them, but not across a word that is a symbol.
    def script_words(m):
        if int(m[2], 16) not in layout.SCRIPTS:
            return m[0]
        out, run = [], bytearray()
        for item in [x.strip() for x in m[4].split(",") if x.strip()] + [None]:
            word = item and re.fullmatch(r"\(\s*void\s*\*\s*\)\s*(0x[0-9A-Fa-f]+|\d+)[uUlL]*", item)
            if word:
                run += int(word[1], 0).to_bytes(4, "big")
                continue
            move(run)
            out += ["(void*)0x%Xu" % int.from_bytes(run[i:i + 4], "big") for i in range(0, len(run), 4)]
            run = bytearray()
            if item:
                out.append(item)
        return m[1] + m[3] + ",".join(out) + "}"

    text = text.replace("((u8*)lbl_80003FF0)", "0x80003FF0u")
    text = re.sub(r"\(\s*u8\s*\*\s*\)\s*&?(\w+)\s*\+\s*(0x[0-9A-Fa-f]+|\d+)", number, text)
    text = re.sub(r"(\bvoid\s*\*\s*\w+_(80[0-9A-F]{6}))(\[\w*\][^={};]*=\s*\{)([^{}]*)\}", script_words, text)
    return re.sub(r"(\bu8 \w+_(80[0-9A-F]{6}))(\[\w*\][^={};]*=\s*\{)([\s\w,]*)\}", script, text)


def compile_c(gcc, out, src, flags):
    cplusplus = src.endswith(".cpp")
    if cplusplus:
        flags = ["-fpermissive"] + [f for f in flags if not f.startswith("-std=")]
    pre = [f for f in flags if f.startswith(("-I", "-D", "-include")) or f.endswith(".h")]
    r = subprocess.run([gcc, "-E", "-P", *flags, src], capture_output=True, text=True, errors="surrogateescape")
    if r.returncode:
        sys.stderr.write(r.stderr)
        return 1
    text = SCRATCH_CLEAR.sub(";", apply_fixes(r.stdout))
    # CodeWarrior returns a 2-byte struct in the high half of r3, and the function computes it as an integer.
    text = re.sub(r"^extern (\w+Cursor) cursorBiosGetPos\(u16 \w+\);",
                  r'extern \1 cursorBiosGetPos(u16) __asm__("ps3_cursor_pos");', text, flags=re.M)
    text = text.replace("\nvolatile PPCWGPipe GXWGFifo", "\nextern volatile PPCWGPipe GXWGFifo")
    for name, mangled in MANGLED.items():
        if cplusplus:
            text = re.sub(r"^(\w+ %s\([^;{]*\));" % name, r'\1 __asm__("%s");' % mangled, text, flags=re.M)
        else:
            text = re.sub(r"\b%s\b" % name, mangled, text)
    if "/game/data/" in src:
        text = game_data(text)
    text = PIPE_WRITE.sub(r"__GXPut_\1(\2);", PIPE_UNION.sub("GXWGFifo", text))
    tok, asm_functions = rewrite(tokens(text), cplusplus)
    if "0xCC008000" in text.replace("GXWGFifo : 0xCC008000", ""):
        raise SystemExit("cc.py: a store to the write-gather pipe that no pattern knows")
    base = os.path.splitext(out)[0]
    source = base + (".ii" if cplusplus else ".i")
    if asm_functions:
        with open(base + ".asm.txt", "w") as f:
            f.write("\n".join(asm_functions) + "\n")
    rest = []
    skip = False
    for f in flags:
        if skip:
            skip = False
        elif f == "-include":
            skip = True
        elif f not in pre:
            rest.append(f)
    serial = 0
    text = "".join(tok)
    for _ in range(MAX_PASSES):
        with open(source, "w", errors="surrogateescape") as f:
            f.write(text)
        r = subprocess.run([gcc, "-fpreprocessed", *rest, "-fplugin-arg-ptr32-abi=" + base + ".abi",
                            "-fplugin-arg-ptr32-calls=" + CALLS,
                            "-c", source, "-o", out], capture_output=True, text=True, errors="surrogateescape")
        if r.returncode == 0:
            break
        found = {(int(a), int(b), n, False) for a, b, n in CONFLICT.findall(r.stderr)}
        if not found:
            # One call at a time, as each rename covers the calls after it.
            found = {(int(a), int(b), n, True) for a, b, n in ARGUMENTS.findall(r.stderr)[:1]}
        found = sorted(found, reverse=True)
        if not found:
            break
        lines = text.split("\n")
        starts = [0]
        for line in lines:
            starts.append(starts[-1] + len(line) + 1)
        progress = False
        for line, col, name, is_call in found:
            raw = lines[line - 1].encode(errors="surrogateescape")[:col - 1].decode(errors="surrogateescape")
            offset = starts[line - 1] + len(raw)
            if text[offset:offset + len(name)] != name:
                continue
            tok = tokens(text[:offset])
            index = len(tok)
            tok += tokens(text[offset:])
            if is_call:
                index = unprototyped(tok, index, name)
                if index is None:
                    continue
            serial += 1
            rename(tok, index, name, serial)
            text = "".join(tok)
            progress = True
        if not progress:
            break
    # CodeWarrior emits no symbol for an inline function, GCC does: the function's own object has the strong one.
    weak = [] if r.returncode or cplusplus else sorted(set(INLINE.findall(text)))
    if weak:
        subprocess.run([gcc[:-3] + "objcopy", *("--weaken-symbol=" + n for n in weak), out], check=True)
    with open(out + ".log", "w", errors="surrogateescape") as f:
        f.write(r.stderr)
    with open(out + ".status", "w") as f:
        f.write("failed" if r.returncode else "ok")
    return r.returncode


def main():
    gcc, out, src, *flags = sys.argv[1:]
    os.makedirs(os.path.dirname(out), exist_ok=True)
    sys.exit(compile_c(gcc, out, src, flags))


main()
