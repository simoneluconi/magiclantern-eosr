#!/usr/bin/env python3
"""List a card folder through ML's FIO_FindFirstEx / FIO_FindNextEx (CallFunction).
DIGIC 7/8/X struct fio_file: mode u16 @0, size u32 @8 (low 32 bits), timestamp @0x10, name @0x18.
  python3 ogls.py [A:/DCIM/...] [--last N]
"""
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ogptp  # noqa: E402

path = sys.argv[1] if len(sys.argv) > 1 and not sys.argv[1].startswith("-") else "A:/DCIM"
last = int(sys.argv[sys.argv.index("--last") + 1]) if "--last" in sys.argv else 0
m = ogptp.ML()
buf = m.call("__mem_malloc", 0x200, 0, m.addr("build_version"), 0)
m.setmem(buf, path.encode() + b"\0")
ent = buf + 0x100
rows = []
d = m.call("FIO_FindFirstEx", buf, ent)
if d in (0, 1) or d >= 0xFFFFFF00:
    print("cannot open %s (%08X)" % (path, d))
else:
    while True:
        raw = m.mem(ent, 0x98)
        mode, = struct.unpack_from("<H", raw, 0)
        size, = struct.unpack_from("<I", raw, 8)
        ts, = struct.unpack_from("<I", raw, 0x10)
        name = raw[0x18:0x98].split(b"\0")[0].decode(errors="replace")
        rows.append((name, mode, size, ts))
        if m.call("FIO_FindNextEx", d, ent) != 0:
            break
    m.call("FIO_FindClose", d)
m.call("__mem_free", buf)
for name, mode, size, ts in rows[-last:] if last else rows:
    print("%-14s %s %12d  %s" % (name, "dir " if mode & 0x10 else "file", size,
                                  time.strftime("%Y-%m-%d %H:%M:%S", time.gmtime(ts))))
print("%d entries" % len(rows))
