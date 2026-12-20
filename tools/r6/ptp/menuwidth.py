#!/usr/bin/env python3
"""menuwidth.py TREE BIN...: every ML menu entry built for R6 (name present in the binaries), laid out as
menu.c does, with the real RBF widths:
- entry row (entry_print): FONT_LARGE = argnor32. Top level: x = MENU_OFFSET 38, x_end 717; in a submenu of
  width W (submenu_width, default 600): x = bx + 48, x_end = bx + W, bx = (720 - W) / 2. The value moves left
  when name + value do not fit, and is drawn over the name when it still does not (xval = x): flagged when
  name + gap + longest value > room (room less 35 px for the Q icon of top-level entries with children).
- submenu title (submenu_display, grey bar): FONT_CANON = argnor32 on R6 (no BFNT), from bx + 15 to the Q icon
  at 720 - bx - 45. Entries with children open a submenu titled with their name (width = their submenu_width);
  entries without children get a promoted one-item submenu (width 710) when edited.
Values set at run time by update functions (MENU_SET_VALUE) are measured only if they are literals.
TREE is the ML source tree (from this folder: ../../..). No camera needed."""
import glob
import re
import struct
import sys

tree = sys.argv[1]
bins = b"".join(open(f, "rb").read() for f in sys.argv[2:])


def font(name):
    raw = open(tree + "/data/fonts/%s.rbf" % name, "rb").read()
    charSize, points, height, maxWidth, first, last, unk, wmap, cmap = struct.unpack_from("<9i", raw, 72)
    return {c: raw[wmap + i] for i, c in enumerate(range(first, last + 1))}


L = font("argnor32")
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
            s = s.replace(r"\n", "\n").replace(r"\"", '"').replace("\\\\", "\\")
            out += s.encode("latin-1", "replace")
    return out


def w(b):
    b = re.sub(rb"%[-+ 0#]*\d*(?:\.\d+)?l*[duxX]", b"1234", b)
    b = re.sub(rb"%[-+ 0#]*\d*(?:\.\d+)?s", b"Sample", b)
    return sum(L.get(c, 0) for c in b)


def strip_comments(src):
    out, i, n = [], 0, len(src)
    while i < n:
        if src.startswith("//", i):
            j = src.find("\n", i); i = n if j < 0 else j
        elif src.startswith("/*", i):
            j = src.find("*/", i + 2); i = n if j < 0 else j + 2
        elif src[i] in "\"'":
            q = src[i]; j = i + 1
            while j < n and src[j] != q:
                j += 2 if src[j] == "\\" else 1
            out.append(src[i:j + 1]); i = j + 1
        else:
            out.append(src[i]); i += 1
    return "".join(out)


def match_brace(s, i):
    """s[i] == '{': index of the matching '}' (strings skipped)"""
    d, j, n = 0, i, len(s)
    while j < n:
        c = s[j]
        if c == '"':
            j += 1
            while s[j] != '"':
                j += 2 if s[j] == "\\" else 1
        elif c == "{":
            d += 1
        elif c == "}":
            d -= 1
            if d == 0:
                return j
        j += 1
    return n


def split_top(s):
    """the {...} items at depth 0 of an initializer body"""
    items, j = [], 0
    while True:
        k = s.find("{", j)
        if k < 0:
            return items
        e = match_brace(s, k)
        items.append(s[k + 1:e])
        j = e + 1


def fields(body):
    """field -> raw text, only at depth 0 of an entry"""
    out, i, n = {}, 0, len(body)
    for m in re.finditer(r"\.(\w+)\s*=", body):
        pass
    depth, j, start = 0, 0, None
    tokens = []
    while j < n:
        c = body[j]
        if c == '"':
            j += 1
            while body[j] != '"':
                j += 2 if body[j] == "\\" else 1
        elif c in "({[":
            depth += 1
        elif c in ")}]":
            depth -= 1
        elif c == "." and depth == 0:
            m = re.match(r"\.(\w+)\s*=", body[j:])
            if m:
                tokens.append((m.group(1), j + m.end()))
        j += 1
    for k, (name, pos) in enumerate(tokens):
        end = tokens[k + 1][1] if k + 1 < len(tokens) else n
        val = body[pos:end]
        val = re.sub(r",\s*\.\w+\s*=\s*$", "", val)
        out[name] = val
    return out


rows = []
stats = {"entries": 0, "skipped": 0, "measured": 0}
widest = []


def walk(entries_text, in_sub, sub_w, f, parent):
    for body in split_top(entries_text):
        fl = fields(body)
        if "name" not in fl:
            continue
        stats["entries"] += 1
        name = cstr(fl["name"])
        if not name or (len(name) >= 6 and name not in bins):
            stats["skipped"] += 1
            continue
        stats["measured"] += 1
        widest.append((w(name), name.decode("latin-1"), parent))
        nw = w(name)
        values = []
        if "choices" in fl:
            values = [cstr(x) for x in re.findall(r"(?:%s)(?:\s*%s)*" % (TOK, TOK), fl["choices"])]
        elif "max" in fl and re.match(r"\s*1\s*,?\s*$", fl["max"]):
            values = [b"OFF", b"ON"]
        vw = max([w(v) for v in values] or [0])
        has_children = "children" in fl
        if in_sub:
            bx = (720 - sub_w) // 2
            room = sub_w - 48
        else:
            room = 717 - 38 - (35 if has_children else 0)
        gap = L.get(ord("0"), 0)
        need = nw + gap + vw
        if need > room:
            longest = max(values, key=w).decode("latin-1") if values else ""
            rows.append(("ROW", need - room, f, parent, name.decode("latin-1"), "name %d + value %d (%s) > %d" %
                         (nw, vw, longest, room)))
        # submenu title
        if has_children:
            cw = int(fl["submenu_width"].strip(" ,\n")) if "submenu_width" in fl and fl["submenu_width"].strip(" ,\n").isdigit() else 600
            cw = min(cw, 710)
        else:
            cw = 710
        bx = (720 - cw) // 2
        troom = (720 - bx - 45) - (bx + 15) - 8
        if nw > troom:
            rows.append(("TITLE", nw - troom, f, parent, name.decode("latin-1"), "title %d > %d (submenu width %d)" % (nw, troom, cw)))
        if has_children:
            ch = fl["children"]
            k = ch.find("{")
            if k >= 0:
                e = match_brace(ch, k)
                walk(ch[k + 1:e], True, cw, f, name.decode("latin-1"))


files = glob.glob(tree + "/src/*.c") + [f for m in ("opengate", "alli", "fps24", "lua", "file_man", "bleusb")
                                        for f in glob.glob(tree + "/modules/%s/*.c" % m)]
for f in files:
    src = strip_comments(open(f, encoding="utf-8", errors="replace").read())
    for m in re.finditer(r"struct\s+menu_entry\s+\w+\s*\[\s*\]\s*=\s*\{", src):
        k = m.end() - 1
        e = match_brace(src, k)
        walk(src[k + 1:e], False, 600, f.replace(tree + "/", ""), "")
rows.sort(key=lambda r: -r[1])
print("argnor32: '0' %d px, 'm' %d, 'a' %d" % (L[ord("0")], L[ord("m")], L[ord("a")]))
for kind, over, f, parent, name, why in rows:
    print("%-5s +%3d px  %-28s %-26s %s  [%s]" % (kind, over, name[:28], ("in " + parent)[:26] if parent else "top level", why, f))
print("%d problems; %s" % (len(rows), stats))
for nw, name, parent in sorted(widest, reverse=True)[:12]:
    print("  widest name %3d px  %s%s" % (nw, name, ("  (in " + parent + ")") if parent else ""))
