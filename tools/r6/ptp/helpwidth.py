#!/usr/bin/env python3
"""helpwidth.py TREE BIN...: width in pixels (FONT_MED = argnor23.rbf) of every ML menu help line
(.help, .help2, MENU_SET_HELP, MENU_SET_WARNING) in src/ and the R6 modules, as menu.c draws them:
print_help_line() has 700 px; a longer line is condensed by at most 1 px per char, and what still does
not fit is cut. Only strings present in the given binaries (autoexec.bin, .mo) are reported, i.e. the
ones built for R6. Format specifiers are measured with a typical value.
TREE is the ML source tree (from this folder: ../../..). No camera needed.
LIMIT=N (env) lists every line wider than N px (default 700). On the R6 LCD a 693 px line already
looks cut (it ends at x 703 of 720): use LIMIT=660."""
import glob
import os
import re
import struct
import sys

LIMIT = int(os.environ.get("LIMIT", "700"))
tree = sys.argv[1]
bins = b"".join(open(f, "rb").read() for f in sys.argv[2:])

# font widths
raw = open(tree + "/data/fonts/argnor23.rbf", "rb").read()
o = 8 + 64
charSize, points, height, maxWidth, first, last, unk, wmap, cmap = struct.unpack_from("<9i", raw, o)
W = [0] * 256
for i, c in enumerate(range(first, last + 1)):
    if c < 256:
        W[c] = raw[wmap + i]

# SYM_ macros
syms = {}
for m in re.finditer(r'#define\s+(SYM_\w+)\s+"((?:\\x[0-9A-Fa-f]{2})+)"', open(tree + "/src/bmp.h").read()):
    syms[m.group(1)] = bytes(int(h, 16) for h in re.findall(r"\\x([0-9A-Fa-f]{2})", m.group(2)))

LIT = r'"(?:[^"\\\n]|\\.)*"'
TOK = r'(?:%s|SYM_\w+)' % LIT


def cstr(expr):
    out = b""
    for t in re.findall(TOK, expr):
        if t.startswith("SYM_"):
            out += syms.get(t, b"?")
        else:
            s = t[1:-1]
            s = re.sub(r"\\x([0-9A-Fa-f]{2})", lambda m: chr(int(m.group(1), 16)), s)
            s = s.replace(r"\n", "\n").replace(r"\"", '"').replace("\\\\", "\\").replace(r"\t", "\t")
            out += s.encode("latin-1", "replace")
    return out


def fmt_sample(b):
    b = re.sub(rb"%[-+ 0#]*\d*(?:\.\d+)?l*[du]", b"1234", b)
    b = re.sub(rb"%[-+ 0#]*\d*(?:\.\d+)?l*[xX]", b"1A2B", b)
    b = re.sub(rb"%[-+ 0#]*\d*(?:\.\d+)?s", b"Sample", b)
    b = b.replace(b"%%", b"%")
    return b


def width(b):
    return sum(W[c] for c in b)


files = glob.glob(tree + "/src/*.c") + [f for m in ("opengate", "alli", "fps24", "lua", "file_man", "bleusb")
                                        for f in glob.glob(tree + "/modules/%s/*.c" % m)]
pat = re.compile(r'(?:\.help2?\s*=\s*|MENU_SET_HELP\s*\(\s*|MENU_SET_WARNING\s*\(\s*\w+\s*,\s*)((?:\s*%s)+)' % TOK)
# MENU_SET_WARNING / MENU_SET_HELP calls whose text is picked by a condition (a ? "x" : "y"): each
# group of adjacent literals inside the call (up to the closing ");") is one candidate text
call = re.compile(r'MENU_SET_(?:WARNING|HELP)\s*\((.*?)\)\s*;', re.S)
grp = re.compile(r'(?:\s*%s)+' % TOK)
rows = []
seen = set()
for f in files:
    src = open(f, encoding="utf-8", errors="replace").read()
    found = [(m.start(), cstr(m.group(1))) for m in pat.finditer(src)]
    for m in call.finditer(src):
        for g in grp.finditer(m.group(1)):
            found.append((m.start(), cstr(g.group(0))))
    for pos, s in found:
        if (f, s) in seen:
            continue
        seen.add((f, s))
        line_no = src[:pos].count("\n") + 1
        for part in s.split(b"\n"):
            if not part:
                continue
            probe = re.split(rb"%", part)[0][:24]
            if len(probe) >= 8 and probe not in bins:
                continue
            p = fmt_sample(part)
            w = width(p)
            n = len(p)
            fit = w - (n - 1)
            if w > LIMIT:
                rows.append((fit > 700, w, fit, f.replace(tree + "/", ""), line_no, part.decode("latin-1")))
rows.sort(key=lambda r: (not r[0], -r[2]))
print("font %d px high; widths: 'a' %d, 'm' %d, ' ' %d" % (height, W[ord("a")], W[ord("m")], W[ord(" ")]))
for cut, w, fit, f, ln, s in rows:
    print("%s %4d px (condensed %4d)  %s:%d\n      %s" % ("CUT " if cut else "tight", w, fit, f, ln, s))
print("%d lines over %d px, %d cut" % (len(rows), LIMIT, sum(1 for r in rows if r[0])))
