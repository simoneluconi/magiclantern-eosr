#!/usr/bin/env python3
"""On the camera card: TO is removed (if it is there) and FROM renamed to it.

  python3 camput.py A:/ML/MODULES/GYROLOG.MO~ A:/ML/MODULES/GYROLOG.MO

For ptp_putfiles.sh: a file whose transfer is a multiple of 512 bytes hangs the R6, so it goes
up under another name. Needs the .sym of the build that runs (OGPTP_SYM, else from the card)."""
import sys

import ogptp

if len(sys.argv) != 3:
    sys.exit(__doc__)
m = ogptp.ML()
a = m.call("__mem_malloc", 0x200, 0, m.addr("build_version"), 0)
if not a:
    sys.exit("no memory on the camera")
b = a + 0x100
m.setmem(a, sys.argv[1].encode() + b"\0")
m.setmem(b, sys.argv[2].encode() + b"\0")
if not m.call("config_flag_file_setting_load", a):
    sys.exit("%s is not on the card: nothing changed" % sys.argv[1])
m.call("FIO_RemoveFile", b)
rc = m.call("FIO_RenameFile", a, b)
m.call("__mem_free", a)
print("rename %s -> %s: %X" % (sys.argv[1], sys.argv[2], rc))
sys.exit(1 if rc else 0)
