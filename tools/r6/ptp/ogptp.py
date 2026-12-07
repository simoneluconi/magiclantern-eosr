#!/usr/bin/env python3
"""ML CHDK PTP helpers on one PTP session (keeps Canon's remote mode): files, calls, keys.

  python3 ogptp.py [--remote] STEP [STEP ...]
    tail FILE [N]        last N lines of a text file on the card (e.g. ML/LOGS/OPENGATE.LOG)
    get FILE LOCAL       download a file
    peek SYMBOL          32-bit value of an ML variable (address from the .sym, see below)
    call SYMBOL [ARGS]   call an ML core function (or a 0x address, Thumb: odd), print the return value
    key NAME[xN]         fake button press + release (see KEYS)
    shot NAME            ML screenshot, saved as $OGPTP_SHOTS/NAME.BMP (.png if Pillow is installed)
    op CODE              raw PTP operation without data, e.g. op 0x9134
    wait MS
--remote: SetRemoteMode/EventMode + LV on the camera screen first (else the camera shows
the PC connection screen and LV is stopped).

Environment:
  OGPTP_SYM    local .sym of the build on the card (platform/R6.190/build/R6_190.sym or
               ML/modules/R6_190.sym from the zip). Without it the .sym is downloaded from the
               card (ML/MODULES/R6_190.SYM) at the first symbol lookup.
  OGPTP_SHOTS  folder for `shot` (default: current folder)

Needs: pyusb (libusb-1.0), USB access to the camera (root or a udev rule), and an ML build with
CONFIG_PTP=y CONFIG_PTP_CHDK=y on the card. Close ptpcam / gphoto2 / other PTP clients first.

USB rules followed by the transport below:
  - every bulk read asks for 1 MiB (a multiple of 1024): the R6 sends 1024-byte SuperSpeed
    packets; a short first read left the camera stuck (ERR70)
  - GetMemory pieces are <= 128 KiB (ML copies each into an AllocateMemory buffer; >= 512 KiB
    may reach shoot_malloc -> ERR70 in PC connection mode)
"""
import os
import struct
import sys
import time

import usb.core
import usb.util

VID, PID = 0x04A9, 0x32F5          # Canon EOS R6
READ_SZ = 1 << 20

OC_OpenSession, OC_CloseSession = 0x1002, 0x1003
OC_EOS_SetDevicePropValueEx = 0x9110
OC_EOS_SetRemoteMode, OC_EOS_SetEventMode, OC_EOS_GetEvent = 0x9114, 0x9115, 0x9116
OC_CHDK = 0x9999
DPC_EOS_EVFOutputDevice, DPC_EOS_EVFMode = 0xD1B0, 0xD1B3
RC_OK = 0x2001

CHDK = OC_CHDK
KEYS = {
    "menu": (0x0C, 0x0D), "info": (0x0E, 0x0F), "play": (0x12, 0x13), "trash": (0x14, 0x15),
    "q": (0x2B, 0x2C), "rate": (0x32, 0x33), "set": (0x0A, 0x0B), "zoom": (0x1C, 0x1D),
    "up": (0x77, 0x76), "down": (0x7E, 0x76), "left": (0x7B, 0x76), "right": (0x7A, 0x76),
    "half": (0x9F, 0xA0), "wheelup": (0x00, None), "wheeldown": (0x01, None),
    "dialleft": (0x08, None), "dialright": (0x09, None),
    "rec": (0x2D, 0x2E),            # movie REC button (platform/R6.190/gui.h)
}


class PTP:
    """Minimal PTP transport over pyusb."""

    def __init__(self):
        self.dev = usb.core.find(idVendor=VID, idProduct=PID)
        if self.dev is None:
            sys.exit("camera not found (USB cable? on WSL: usbipd attach?)")
        try:
            if self.dev.is_kernel_driver_active(0):
                self.dev.detach_kernel_driver(0)
        except (NotImplementedError, usb.core.USBError):
            pass
        self.dev.set_configuration()
        intf = self.dev.get_active_configuration()[(0, 0)]
        eps = intf.endpoints()
        bulk = [e for e in eps if usb.util.endpoint_type(e.bmAttributes) == usb.util.ENDPOINT_TYPE_BULK]
        self.ep_out = [e for e in bulk if usb.util.endpoint_direction(e.bEndpointAddress) == usb.util.ENDPOINT_OUT][0]
        self.ep_in = [e for e in bulk if usb.util.endpoint_direction(e.bEndpointAddress) == usb.util.ENDPOINT_IN][0]
        self.tid = 0

    def _read(self, timeout=10000):
        while True:
            b = bytes(self.ep_in.read(READ_SZ, timeout))
            if b:          # skip a zero-length packet ending the previous data phase
                return b

    def _container(self, ctype, code, params=(), payload=b""):
        return struct.pack("<IHHI", 12 + 4 * len(params) + len(payload), ctype, code, self.tid) + \
            b"".join(struct.pack("<I", p) for p in params) + payload

    def op(self, code, params=(), data_out=None, timeout=10000):
        """-> (response code, response params, data_in bytes)"""
        self.tid += 1
        self.ep_out.write(self._container(1, code, params), timeout)
        if data_out is not None:
            self.ep_out.write(self._container(2, code, (), data_out), timeout)
        data = b""
        while True:
            b = self._read(timeout)
            length, ctype, rcode, _ = struct.unpack_from("<IHHI", b)
            if ctype == 2:                       # data phase: read until complete
                buf = bytearray(b)
                while len(buf) < length:
                    buf += self._read(timeout)
                data = bytes(buf[12:length])
                continue
            if ctype == 3:
                n = (length - 12) // 4
                return rcode, struct.unpack_from("<%dI" % n, b, 12), data

    # --- ML (CHDK opcode 0x9999) ---
    def ml_version(self):
        return self.op(OC_CHDK, (0,))

    def mem(self, addr, n):
        out = bytearray()
        while n > 0:
            k = min(n, 128 * 1024)
            rc, _, d = self.op(OC_CHDK, (1, addr, k))
            if rc != RC_OK or len(d) != k:
                raise IOError("GetMemory %08X+%X rc=%04X" % (addr, k, rc))
            out += d
            addr += k
            n -= k
        return bytes(out)

    def u32(self, addr):
        return struct.unpack("<I", self.mem(addr, 4))[0]

    # --- Canon EOS remote mode / PC live view ---
    def eos_init(self):
        for code, p in ((OC_EOS_SetRemoteMode, 1), (OC_EOS_SetEventMode, 1)):
            rc, _, _ = self.op(code, (p,))
            print("  %04X(%d) -> %04X" % (code, p, rc))
        self.op(OC_EOS_GetEvent)

    def eos_setprop(self, prop, value):
        rc, _, _ = self.op(OC_EOS_SetDevicePropValueEx, (), struct.pack("<III", 12, prop, value))
        print("  SetPropEx %04X=%d -> %04X" % (prop, value, rc))
        return rc


class ML(PTP):
    def __init__(self):
        super().__init__()
        rc = self.op(OC_OpenSession, (1,))[0]
        if rc not in (RC_OK, 0x201E):  # 201E = session already open
            raise IOError("OpenSession rc=%04X" % rc)
        self.sym = None

    def remote(self, out=1):
        self.eos_init()
        self.eos_setprop(DPC_EOS_EVFMode, 1)
        self.eos_setprop(DPC_EOS_EVFOutputDevice, out)
        time.sleep(2)

    def download(self, path):
        name = path.encode()
        rc, _, _ = self.op(CHDK, (4, 0), name)
        if rc != RC_OK:
            raise IOError("TempData rc=%04X" % rc)
        rc, _, d = self.op(CHDK, (6,), timeout=30000)
        if rc != RC_OK:
            raise IOError("DownloadFile %s rc=%04X" % (path, rc))
        return d

    def symbols(self):
        if self.sym is None:
            self.sym = {}
            # OGPTP_SYM = local .sym of the build on the card: no card read (e.g. when
            # ML's heap cannot hold the download)
            local = os.environ.get("OGPTP_SYM")
            text = open(local).read() if local else self.download("ML/MODULES/R6_190.SYM").decode(errors="replace")
            for line in text.splitlines():
                parts = line.split()
                if len(parts) == 2:
                    self.sym[parts[1]] = int(parts[0], 16)
        return self.sym

    def addr(self, name):
        a = self.symbols().get(name)
        if a is None:
            raise KeyError("unknown symbol " + name)
        return a

    def call(self, fn, *args):
        """fn: symbol name or address (Thumb functions: odd address); at most 6 args"""
        if isinstance(fn, str):
            fn = self.addr(fn)
        data = struct.pack("<%dI" % (1 + len(args)), fn, *[a & 0xFFFFFFFF for a in args])
        rc, par, _ = self.op(CHDK, (3,), data, timeout=30000)
        if rc != RC_OK:
            raise IOError("CallFunction rc=%04X" % rc)
        return par[0] if par else None

    def setmem(self, addr, data):
        rc, _, _ = self.op(CHDK, (2, addr, len(data)), bytes(data))
        if rc != RC_OK:
            raise IOError("SetMemory rc=%04X" % rc)

    def shot(self, name, local):
        """ML screenshot (overlay + LV) to A:/NAME.BMP, downloaded, then removed from the card.
        take_screenshot runs here in Canon's PTP task."""
        fname = (name.upper() + ".BMP").encode() + b"\0"
        buf = self.call("__mem_malloc", 64, 0, self.addr("build_version"), 0)
        if not buf:
            raise IOError("no memory")
        try:
            self.setmem(buf, fname)
            ok = self.call("take_screenshot", buf, 3)
            d = self.download(fname[:-1].decode())
            open(local, "wb").write(d)
            self.call("FIO_RemoveFile", buf)
            return ok, len(d)
        finally:
            self.call("__mem_free", buf)

    def key(self, name, n=1):
        press, rel = KEYS[name]
        fsb = self.addr("fake_simple_button")
        for _ in range(n):
            self.call(fsb, press)
            time.sleep(0.15)
            if rel is not None:
                self.call(fsb, rel)
            time.sleep(0.3)


def main(argv):
    m = ML()
    if argv and argv[0] == "--remote":
        argv = argv[1:]
        m.remote()
    i = 0
    while i < len(argv):
        s = argv[i]; i += 1
        if s == "tail":
            f = argv[i]; i += 1
            n = 20
            if i < len(argv) and argv[i].isdigit():
                n = int(argv[i]); i += 1
            lines = m.download(f).decode(errors="replace").splitlines()
            print("\n".join(lines[-n:]))
        elif s == "get":
            f, local = argv[i], argv[i + 1]; i += 2
            d = m.download(f)
            open(local, "wb").write(d)
            print("got %s %d bytes" % (f, len(d)))
        elif s == "peek":
            name = argv[i]; i += 1
            print("%s = 0x%08X" % (name, m.u32(m.addr(name))))
        elif s == "call":
            name = argv[i]; i += 1
            if name.startswith("0x"):
                name = int(name, 16)        # address (Thumb functions: odd)
            args = []
            while i < len(argv) and (argv[i].isdigit() or argv[i].startswith("0x")):
                args.append(int(argv[i], 0)); i += 1
            print("%s -> 0x%08X" % (name if isinstance(name, str) else hex(name), m.call(name, *args)))
        elif s == "key":
            k = argv[i]; i += 1
            n = 1
            if "x" in k and k.rsplit("x", 1)[1].isdigit():
                k, n = k.rsplit("x", 1)[0], int(k.rsplit("x", 1)[1])
            m.key(k, n)
            print("key %s x%d" % (k, n))
        elif s == "shot":
            name = argv[i]; i += 1
            out = os.environ.get("OGPTP_SHOTS", ".")
            os.makedirs(out, exist_ok=True)
            local = os.path.join(out, "%s.BMP" % name.upper())
            ok, n = m.shot(name, local)
            try:
                from PIL import Image
                Image.open(local).save(local[:-4] + ".png")
                local = local[:-4] + ".png"
            except Exception:
                pass
            print("shot %s (%d bytes, take_screenshot %d)" % (local, n, ok))
        elif s == "op":  # raw PTP operation without data, e.g. op 0x9134 (MovieSelectSWOff)
            code = int(argv[i], 0); i += 1
            rc, par, _ = m.op(code)
            print("op %04X -> %04X %s" % (code, rc, list(par)))
        elif s == "wait":
            time.sleep(int(argv[i]) / 1000); i += 1
        else:
            sys.exit("unknown step " + s)


if __name__ == "__main__":
    main(sys.argv[1:])
