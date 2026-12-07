#!/usr/bin/env python3
"""Restart the R6 over USB: PROP_REBOOT (0x80010003) = 0, len 4, through ML's prop_request_change,
as Canon's firmware update "complete" dialogs request it and ML's "Format card, keep ML" does
(src/property.c allows exactly this request, platform/R6.190/property_whitelist.h). The camera
restarts by itself and ML loads again from the card. Re-attach USB afterwards.
Refuses while recording.
  OGPTP_SYM=... python3 camreboot.py
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ogptp  # noqa: E402

PROP_REBOOT = 0x80010003
m = ogptp.ML()
if m.u32(m.addr("__recording")):
    sys.exit("recording: not restarting")
buf = m.call("__mem_malloc", 16, 0, m.addr("build_version"), 0)
if not buf:
    sys.exit("no memory")
m.setmem(buf, struct.pack("<I", 0))
print("prop_request_change(PROP_REBOOT, 0, 4)")
try:
    m.call("prop_request_change", PROP_REBOOT, buf, 4)
except Exception as e:      # the camera may drop USB before answering
    print("(no answer:", e, ")")
print("restart requested; re-attach USB in ~10 s")
