#!/usr/bin/env python3
"""Talk to a development build (CONFIG_PTP=y) of platform/R5.221 on an EOS R5 with firmware 2.2.1.

  r5usb.py info                      is the camera there, which build runs
  r5usb.py temperature               the camera's temperature sensors
  r5usb.py menu [open|close|up|down|left|right|set|info|message]   Magic Lantern's menu on the camera
                                     screen; without a word: its state
  r5usb.py menu screenshot FILE.png  what the camera screen shows: Canon's graphics and Magic Lantern's,
                                     over grey where the live view image is
  r5usb.py read ADDRESS SIZE FILE    copy camera memory to a file
  r5usb.py get B:/NAME FILE          copy a file from the card
  r5usb.py update autoexec.bin       replace B:/AUTOEXEC.BIN
  r5usb.py install-ml FOLDER         copy Magic Lantern's folder "ML" to the card, below B:/ML/; files that
                                     are the same already stay as they are

Needs pyusb and libusb. WSL: attach the camera with usbipd first (see docs/r5/USB-PTP.md).
Only one program can use the camera at a time.
"""
import argparse
import contextlib
import os
import signal
import struct
import sys
import threading
import time
import zlib

VID, PID = 0x04A9, 0x32F4       # Canon EOS R5
OC = 0x9999
OK = 0x2001
ERRORS = {0x2002: "the camera reports an error", 0x2005: "operation unknown: our build is not running",
          0x2006: "this build does not offer the operation", 0x2019: "camera busy"}
READ_SIZE = 1 << 20             # Canon sends 1024-byte packets: always ask for a multiple
FIRMWARE_SIGNATURE = 0x22C94093


class CameraError(Exception):
    pass


@contextlib.contextmanager
def no_interrupt():
    """Ctrl-C and kill take effect at the end of the block"""
    old = signal.pthread_sigmask(signal.SIG_BLOCK, {signal.SIGINT, signal.SIGTERM})
    try:
        yield
    finally:
        signal.pthread_sigmask(signal.SIG_SETMASK, old)


class UsbLink:
    """the two bulk endpoints of the camera"""

    def __init__(self):
        import usb.core
        import usb.util
        dev = usb.core.find(idVendor=VID, idProduct=PID)
        if dev is None:
            raise CameraError("no EOS R5 on USB (WSL: is it attached with usbipd?)")
        try:
            if dev.is_kernel_driver_active(0):
                dev.detach_kernel_driver(0)
        except (NotImplementedError, usb.core.USBError):
            pass
        try:
            # not when it is already set: that resets the endpoints under a running camera
            try:
                config = dev.get_active_configuration()
            except usb.core.USBError:
                dev.set_configuration()
                config = dev.get_active_configuration()
        except usb.core.USBError as e:
            raise CameraError("cannot open the camera (%s): run as root or add a udev rule" % e)
        bulk = [e for e in config[(0, 0)]
                if usb.util.endpoint_type(e.bmAttributes) == usb.util.ENDPOINT_TYPE_BULK]
        self.out = next(e for e in bulk if not e.bEndpointAddress & 0x80)
        self.inp = next(e for e in bulk if e.bEndpointAddress & 0x80)
        self.error = usb.core.USBError
        try:                        # an answer left over from an aborted run
            while True:
                self.inp.read(READ_SIZE, 100)
        except usb.core.USBError:
            pass

    def write(self, data):
        try:
            self.out.write(data, 10000)
        except self.error as e:
            raise CameraError("camera does not take commands (%s): switch it off and on" % e)

    def read(self):
        try:
            return bytes(self.inp.read(READ_SIZE, 10000))
        except self.error as e:
            raise CameraError("no answer from the camera (%s)" % e)


class Camera:
    def __init__(self, link):
        self.link, self.tid = link, 0
        self.one_at_a_time = threading.Lock()   # mixed-up transfers leave the camera deaf
        rc = self.op(0x1002, 1)[0]
        if rc not in (OK, 0x201E):      # 0x201E: session already open
            raise CameraError("cannot open a session: 0x%04X" % rc)

    def close(self):
        self.op(0x1003)

    def _read(self):
        while True:
            data = self.link.read()
            if data:                    # an empty packet can end the previous transfer
                return data

    def op(self, code, *params, data=None):
        """-> response code, response values, data from the camera"""
        # a half-finished operation leaves the camera deaf until it is restarted
        with no_interrupt(), self.one_at_a_time:
            return self._op(code, params, data)

    def _op(self, code, params, data):
        self.tid += 1
        self.link.write(struct.pack("<IHHI%dI" % len(params), 12 + 4 * len(params), 1, code,
                                    self.tid, *params))
        if data is not None:
            self.link.write(struct.pack("<IHHI", 12 + len(data), 2, code, self.tid) + data)
        received, buf = b"", b""
        while True:
            while len(buf) < 12:
                buf += self._read()
            size, kind, rc, tid = struct.unpack_from("<IHHI", buf)
            if size < 12 or kind not in (2, 3):
                raise CameraError("unexpected data from the camera: " + buf[:16].hex())
            while len(buf) < size:
                buf += self._read()
            body, buf = buf[12:size], buf[size:]
            if kind == 2:
                received = body
            elif tid == self.tid:       # an older answer is left from an aborted run
                return rc, struct.unpack("<%dI" % (len(body) // 4), body), received

    def ours(self, *params, data=None):
        rc, values, received = self.op(OC, *params, data=data)
        if rc != OK:
            raise CameraError(ERRORS.get(rc, "camera answered 0x%04X" % rc))
        return values, received

    def info(self):
        v = self.ours(0x5200)[0]
        return {"driver": v[0], "can update": bool(v[1]), "registered": v[2],
                "log": ("not written", "written", "failed")[v[3]] if v[3] < 3 else v[3],
                "camif": struct.unpack("<i", struct.pack("<I", v[4]))[0]}

    def memory(self, address, size):
        out = b""
        while len(out) < size:
            n = min(size - len(out), 1 << 20)
            part = self.ours(1, address + len(out), n)[1]
            if len(part) != n:
                raise CameraError("short answer")
            out += part
        return out

    def file(self, name):
        self.ours(4, 0, data=name.encode("ascii"))
        values, data = self.ours(6)
        if len(data) != values[0]:
            raise CameraError("short file")
        return data

    def temperature(self):
        return decode_temperature(self.ours(0x5204)[1])

    def menu_state(self):
        """Magic Lantern's menu"""
        a, b = self.ours(0x5209, 0)[0], self.ours(0x5209, 1)[0]
        text = self.memory(a[3], 256).split(b"\0")[0].decode("latin1").strip() if a[3] else "none"
        return {"state": MENU_STATES[a[0]] if a[0] < len(MENU_STATES) else a[0], "error": MENU_ERRORS.get(a[1], a[1]),
                "open": bool(a[2]), "failed check": text, "free memory": "%d KB" % (a[4] // 1024),
                "layer": b[0], "Canon's screen": "0x%X" % b[2], "button events": b[3], "last button": "0x%X" % b[4]}

    def menu_press(self, name):
        """a button for Magic Lantern's menu; never reaches Canon's functions"""
        if name in ("open", "close"):
            if self.menu_state()["open"] == (name == "open"):
                return
            name = "trash"
        self.ours(0x5209, 2, MENU_BUTTONS[name])

    def planned_restart(self):
        """Before the power is cut on purpose : Magic Lantern then does not take the next
        start for one after a crash, which would leave out its modules."""
        self.ours(0x5209, 6)

    def menu_message(self):
        self.ours(0x5209, 3)

    def screenshot(self):
        """-> width, height, RGB bytes: all layers of the camera screen over grey (memory reads only)"""
        u32 = lambda a, n: struct.unpack("<%dI" % n, self.memory(a, 4 * n))
        xcm, picture = u32(XCM_PTR, 1)[0], None
        for layer in range(4):
            marv, xy, wh = u32(xcm + 0x1700 + layer * 0x24, 3)
            if not marv:
                break
            head = u32(marv & ~0x40000000, 9)
            x, y, w, h = xy & 0xFFFF, xy >> 16, wh & 0xFFFF, wh >> 16
            if head[0] != 0x5652414D or head[6] != 0x5040100 or not (w and h and x + w <= head[7] and y + h <= head[8]):
                raise CameraError("layer %d is not as expected" % layer)
            if picture is None:
                size, picture = (w, h), bytearray(b"\x5A" * (w * h * 3))
            if (w, h) != size:
                raise CameraError("the layers have different sizes")
            pitch = head[7] * 4
            data = self.memory((head[1] & ~0x40000000) + y * pitch, h * pitch)
            for row in range(h):
                line = data[row * pitch + x * 4:][:w * 4]
                if not any(line[3::4]):
                    continue
                for i, a in enumerate(line[3::4]):
                    if a:
                        at = (row * w + i) * 3
                        for c in range(3):      # blue, green, red, opacity in memory
                            picture[at + c] = (line[4 * i + 2 - c] * a + picture[at + c] * (255 - a)) // 255
        if picture is None:
            raise CameraError("the camera shows no layers")
        return size + (bytes(picture),)

    def errors(self):
        address = struct.unpack("<I", self.memory(ERROR_HISTORY_PTR, 4))[0]
        address &= ~0x40000000      # uncached view of the same memory, which the driver does not read
        if not 0x1000 <= address < 0x40000000:
            raise CameraError("no error history in memory (pointer 0x%08X)" % address)
        return decode_errors(self.memory(address, ERROR_HISTORY_SIZE))

    def update(self, image):
        check_autoexec(image)
        if not self.info()["can update"]:
            raise CameraError("the running build is read-only")
        self._send_new(image)
        self.ours(0x5211, len(image), fnv1a(image))

    def install_file(self, name, data):
        """one file below B:/ML/; the camera reads it back and compares. -> False = it was there already"""
        self.ours(4, 0, data=name.encode("ascii"))
        rc, _, old = self.op(OC, 6)
        if rc == OK and old == data:
            return False
        self._send_new(data, 0x520A)
        self.ours(0x520B, len(data), fnv1a(data))
        return True

    def install_ml(self, folder, say=lambda text: None):
        """-> number of files written, already there, empty (left out: they only hide modules)"""
        files, folders, empty = ml_files(folder)
        written = 0
        # Canon adds a second folder of the same name instead of refusing: the files go there, and after a
        # restart Canon finds the first one again. The camera looks first (0x520C).
        for name in folders:
            self.ours(4, 0, data=name.encode("ascii"))
            self.op(OC, 0x520C)
        for name, path in files:
            with open(path, "rb") as f:
                new = self.install_file(name, f.read())
            written += new
            say(("written  " if new else "the same ") + name)
        return written, len(files) - written, empty

    def _send_new(self, image, op=0x5210):
        """to a temporary file on the card, or to the named one (0x520A)"""
        pos = 0
        while pos < len(image):
            n = min(32000, len(image) - pos)
            if (n + 12) % 512 == 0:     # would need an extra empty packet
                n -= 4
            self.ours(op, pos, data=image[pos:pos + n])
            pos += n


def ml_files(folder):
    """what to copy for a local folder "ML" -> [(name on the card, local path)], [folders on the card], empty files"""
    folder = os.path.abspath(folder)
    if os.path.basename(folder).upper() != "ML" or not os.path.isdir(folder):
        raise CameraError("%s is not a folder named ML" % folder)
    files, folders, empty = [], [], 0
    for at, below, names in os.walk(folder):
        below.sort()
        card = "B:/ML" + "".join("/" + p for p in os.path.relpath(at, folder).split(os.sep) if p != ".")
        for n in sorted(names):
            path = os.path.join(at, n)
            if not os.path.getsize(path):
                empty += 1
                continue
            files.append((card + "/" + n, path))
    # no folder that would stay empty: the camera could not tell that it is there already
    for name, _ in files:
        parts = name.split("/")
        folders += [f for f in ("/".join(parts[:k]) for k in range(2, len(parts))) if f not in folders]
    for name in [f[0] for f in files] + folders:
        if len(name) > 62 or not name.isascii():
            raise CameraError("the camera cannot take this name: " + name)
    return files, folders, empty


MENU_STATES = ("waiting for the display", "running", "left out: the last start did not get through", "failed", "starting",
               "left out: no Magic Lantern files on the card (install-ml)")
MENU_ERRORS = {0: "none", 1: "not enough memory", 2: "Canon's button table not found", 3: "no drawing buffer or no start task",
               4: "a task did not start", 6: "card not writable", 7: "no layer", 10: "Canon uses the memory for the layer"}
MENU_BUTTONS = {"up": 0x00, "down": 0x01, "left": 0x08, "right": 0x09, "set": 0x0A, "info": 0x0E, "trash": 0x14}
XCM_PTR = 0x150C50              # Canon's list of screen layers


def png(width, height, rgb):
    part = lambda k, d: struct.pack(">I", len(d)) + k + d + struct.pack(">I", zlib.crc32(k + d))
    lines = b"".join(b"\0" + rgb[y * width * 3:(y + 1) * width * 3] for y in range(height))
    return (b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">2I5B", width, height, 8, 2, 0, 0, 0)) +
            part(b"IDAT", zlib.compress(lines)) + part(b"IEND", b""))


def fnv1a(data):
    h = 0x811C9DC5
    for b in data:
        h = (h ^ b) * 0x01000193 & 0xFFFFFFFF
    return h


def check_autoexec(image):
    """the same checks the loader in the file makes, plus the firmware it is for"""
    if len(image) < 0x200 or len(image) % 4 or image[-8:-4] != b"\x13\xff\x2f\xe1":
        raise CameraError("not an autoexec.bin")
    x = 0
    for (w,) in struct.iter_unpack("<I", image):
        x ^= w
    if x:
        raise CameraError("autoexec.bin is damaged")
    if struct.pack("<I", FIRMWARE_SIGNATURE) not in image:
        raise CameraError("autoexec.bin is not for EOS R5 firmware 2.2.1")


# names from Canon's own debug output; A is the one Canon writes into the CR3
SENSORS = ("DCDC", "DRAM", "MIMI", "A", "TFT", "SH", "IISA", "IISB")


def decode_temperature(d):
    """-> degrees Celsius for every sensor, None where there is no value"""
    if len(d) != 0x20 + 96 or struct.unpack_from("<2I", d) != (0x504D4554, 1):
        raise CameraError("unexpected temperature data")
    out = {}
    for i, name in enumerate(SENSORS):
        raw, _, rounded = struct.unpack_from("<hHI", d, 0x20 + 12 * i + 4)
        out[name] = None if raw == 0x7FFF or not rounded else raw / 16     # 0: not read yet
    return out


ERROR_HISTORY_PTR = 0x45B4 + 0x6C   # Main::ErrorOperator.c, written at 0xE010A8F8
ERROR_HISTORY_SIZE = 0x164
ASSERT_ID = 101


def decode_errors(d):
    """Canon's error history: 5 error numbers with the 4 latest entries each, newest first.
    Canon does not store file and line of an assert. "word" is a lens value unless our own
    assert handler put a mark there."""
    if len(d) != ERROR_HISTORY_SIZE:
        raise CameraError("error history has the wrong size")
    out = []
    for i in range(5):
        for k in range(4):
            entry = d[0x40 * i + 0x10 * k:][:0x10]
            time_, word, number, _, extra, counter = struct.unpack("<IIHBBI", entry)
            if number not in (0, 0xFFFF):
                out.append({"time": time_, "word": word, "id": number, "extra": extra, "counter": counter})
    return sorted(out, key=lambda e: -e["time"])


def main(argv=None, link=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    s = p.add_subparsers(dest="command", required=True)
    s.add_parser("info")
    s.add_parser("temperature", help="all sensors in degrees Celsius")
    s.add_parser("errors", help="Canon's error history (Err 70 after an assert has id 101)")
    e = s.add_parser("menu", help="Magic Lantern's menu on the camera screen")
    e.add_argument("action", nargs="?", choices=["open", "close", "message", "screenshot"] +
                   [b for b in MENU_BUTTONS if b != "trash"])
    e.add_argument("file", nargs="?", help="for screenshot: the PNG file to write")
    r = s.add_parser("read")
    r.add_argument("address", type=lambda v: int(v, 0))
    r.add_argument("size", type=lambda v: int(v, 0))
    r.add_argument("file")
    g = s.add_parser("get")
    g.add_argument("name")
    g.add_argument("file")
    u = s.add_parser("update")
    u.add_argument("file")
    i = s.add_parser("install-ml", help="Magic Lantern's files to the card")
    i.add_argument("folder", help='the folder "ML" of a build, unpacked from build/magiclantern.zip')
    a = p.parse_args(argv)
    if a.command == "menu" and (a.action == "screenshot") != bool(a.file):
        p.error("a file name belongs to menu screenshot, and only there")
    for sig in (signal.SIGINT, signal.SIGTERM):     # SIGINT too: shells turn it off for background jobs
        signal.signal(sig, signal.default_int_handler)

    try:
        with no_interrupt():
            cam = Camera(link or UsbLink())
        try:
            if a.command == "info":
                for k, v in cam.info().items():
                    print("%-11s %s" % (k, v))
            elif a.command == "temperature":
                for k, v in cam.temperature().items():
                    print("%-5s %s" % (k, "-" if v is None else "%.1f" % v))
            elif a.command == "menu":
                if a.action == "screenshot":
                    data = png(*cam.screenshot())
                    open(a.file, "wb").write(data)
                    print("%d bytes" % len(data))
                elif a.action == "message":
                    cam.menu_message()
                elif a.action:
                    cam.menu_press(a.action)
                else:
                    for k, v in cam.menu_state().items():
                        print("%-17s %s" % (k, v))
            elif a.command == "errors":
                for e in cam.errors():
                    print("%s  id %d%s  word 0x%08X  counter %d" % (      # the camera's own clock
                        time.strftime("%Y-%m-%d %H:%M:%S", time.gmtime(e["time"])), e["id"], " (assert)" if e["id"] == ASSERT_ID else "", e["word"], e["counter"]))
            elif a.command == "read":
                data = cam.memory(a.address, a.size)
                open(a.file, "wb").write(data)
                print("%d bytes" % len(data))
            elif a.command == "get":
                data = cam.file(a.name)
                open(a.file, "wb").write(data)
                print("%d bytes" % len(data))
            elif a.command == "install-ml":
                print("%d files written, %d the same already, %d empty ones left out" % cam.install_ml(a.folder, print))
            else:
                cam.update(open(a.file, "rb").read())
                print("B:/AUTOEXEC.BIN replaced (the old one is B:/AUTOEXEC.OLD). Restart the camera to run it.")
        except KeyboardInterrupt:
            pass
        cam.close()
    except CameraError as e:
        sys.exit("error: %s" % e)


if __name__ == "__main__":
    main()
