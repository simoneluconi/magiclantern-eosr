#!/usr/bin/env python3
"""menushot.py STEP...: drive ML's menu over PTP and take screenshots (e.g. for text width checks).
  dual N        Canon's HDMI display: 1 camera + monitor, 0 monitor only (R6 1.9.0 setter E0CAAF71)
  remote        remote LiveView (SetRemoteMode + EVF output on the camera screen)
  open / close  gui_open_menu / gui_stop_menu
  sel TAB ENTRY select_menu_by_name
  shot NAME     take_screenshot(auto, BMP), download it to $OGPTP_SHOTS/NAME.BMP (default: current
                folder) and remove it from the card
  wait S        sleep S seconds
Example: python3 menushot.py remote open sel Movie "Shutter angle" wait 1 shot angle"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ogptp  # noqa: E402

OUT = os.environ.get("OGPTP_SHOTS", ".")
m = ogptp.ML()
buf = m.call("__mem_malloc", 256, 0, m.addr("build_version"), 0)
log = lambda *x: print(time.strftime("%H:%M:%S"), *x, flush=True)


def root_vram():
    """names of A:/VRAM*.BMP (FIO_FindFirstEx as ogls.py)"""
    m.setmem(buf, b"A:/\0")
    ent = buf + 0x80
    names = []
    d = m.call("FIO_FindFirstEx", buf, ent)
    if d in (0, 1) or d >= 0xFFFFFF00:
        return names
    while True:
        raw = m.mem(ent, 0x98)
        n = raw[0x18:0x18 + 0x40].split(b"\0")[0].decode(errors="replace")
        if n.upper().startswith("VRAM") and n.upper().endswith(".BMP"):
            names.append(n)
        if m.call("FIO_FindNextEx", d, ent):
            break
    m.call("FIO_FindClose", d)
    return names


args = sys.argv[1:]
i = 0
while i < len(args):
    a = args[i]
    if a == "dual":
        v = int(args[i + 1]); i += 1
        log("HDMI display %d -> setter(%d) -> %d" % (m.call(0xE07AE3BD), v, m.call(0xE0CAAF71, v)))
        time.sleep(2)
        log("HDMI display now %d" % m.call(0xE07AE3BD))
    elif a == "remote":
        m.remote(1); time.sleep(3); log("remote LV, lv %d" % m.u32(m.addr("lv")))
    elif a == "open":
        m.call("gui_open_menu"); time.sleep(2); log("menu shown %d" % m.call("gui_menu_shown"))
    elif a == "close":
        m.call("gui_stop_menu"); time.sleep(1); log("menu shown %d" % m.call("gui_menu_shown"))
    elif a == "sel":
        tab, entry = args[i + 1], args[i + 2]; i += 2
        m.setmem(buf, tab.encode() + b"\0")
        m.setmem(buf + 64, entry.encode() + b"\0")
        m.call("select_menu_by_name", buf, buf + 64)
        time.sleep(2)
        log("selected %s > %s" % (tab, entry))
    elif a == "shot":
        name = args[i + 1]; i += 1
        before = set(root_vram())
        log("take_screenshot -> %d" % m.call("take_screenshot", 0, 1))
        time.sleep(1)
        new = sorted(set(root_vram()) - before)
        if not new:
            log("no new VRAM file"); sys.exit(2)
        data = m.download(new[-1])
        os.makedirs(OUT, exist_ok=True)
        open(os.path.join(OUT, "%s.BMP" % name), "wb").write(data)
        m.setmem(buf, ("A:/" + new[-1]).encode() + b"\0")
        m.call("FIO_RemoveFile", buf)
        log("%s: %d bytes (card file %s removed)" % (name, len(data), new[-1]))
    elif a == "wait":
        time.sleep(float(args[i + 1])); i += 1
    i += 1
m.call("__mem_free", buf)
