#!/usr/bin/env python3
"""measure.py TREE "text" ...: width in px of each text in FONT_MED (argnor23.rbf); ~ stands for SYM_DEGREE,
%d for 4 digits. TREE is the ML source tree (from this folder: ../../..). No camera needed."""
import struct
import sys

raw = open(sys.argv[1] + "/data/fonts/argnor23.rbf", "rb").read()
charSize, points, height, maxWidth, first, last, unk, wmap, cmap = struct.unpack_from("<9i", raw, 72)
W = {c: raw[wmap + i] for i, c in enumerate(range(first, last + 1))}
for t in sys.argv[2:]:
    b = t.replace("%d", "1234").replace("%02d", "12").replace("~", "\x83").encode("latin-1")
    w = sum(W.get(c, 0) for c in b)
    print("%4d px %s  %s" % (w, "OK " if w <= 700 else "LONG", t))
