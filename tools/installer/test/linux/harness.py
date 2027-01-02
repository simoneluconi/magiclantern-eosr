"""Cards made of image files, a stand-in for the camera and for GitHub, and the app itself, for the tests on Linux.

Runs as root, only to attach image files that it has made itself as loop devices. The app runs as a normal user and
gets to root only through the test's own "pkexec", which starts nothing but the app's helper on the test card.
"""
import fcntl
import hashlib
import http.server
import io
import json
import os
import random
import shutil
import socket
import struct
import subprocess
import sys
import tarfile
import threading
import time
import urllib.error
import urllib.request
import zipfile

SECTOR = 512
PROGRAM = "Magic-Lantern-Installer"  # as in project/project.json
ASSET = PROGRAM + "-Linux.tar.gz"
SCRIPT_LOG_OK = "fw signature: 0xe95feb0e (expected 0xe95feb0e)\nEnableBootDisk() called\n"
SCRIPT_LOG_BAD = "fw signature: 0x12345678 (expected 0xe95feb0e)\nsignature mismatch, boot flag NOT changed\n"

CLIENT = """#!/usr/bin/python3 -I
import json, socket, sys
s = socket.socket(socket.AF_UNIX); s.connect(%r)
s.sendall(json.dumps([%r] + sys.argv[1:]).encode() + b"\\n")
r = json.loads(s.makefile().readline())
sys.stderr.write(r["err"]); sys.exit(r["code"])
"""


def loop(n, img, readonly=False):
    """Attach an image as /dev/loop<n>. Every test has numbers of its own, so that several can run at once."""
    try:
        with open("/dev/loop-control") as f:
            fcntl.ioctl(f, 0x4C80, n)  # LOOP_CTL_ADD
    except FileExistsError:
        pass
    dev = f"/dev/loop{n}"
    sh("losetup", "-P", *(["-r"] if readonly else []), dev, img)
    return dev


def sh(*cmd, check=True):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if check and r.returncode:
        raise RuntimeError(f"{cmd}: {r.stdout}{r.stderr}")
    return r


class Card:
    """An image file with one partition, as the camera formats a card."""

    def __init__(self, rig, name, size_gb, fs, label="EOS_DIGITAL", camera=True, source=None):
        self.rig, self.fs, self.label = rig, fs, label
        self.img = os.path.join(rig.dir, name + ".img")
        self.loop = None
        self.offset = (8192 if fs == "fat32" else 32768) * SECTOR
        if source:
            sh("cp", "--sparse=always", source, self.img)
            return
        with open(self.img, "wb") as f:
            f.truncate(int(size_gb * 1e9) // SECTOR * SECTOR)
        kind = "c" if fs == "fat32" else "7"
        subprocess.run(["sfdisk", "-q", self.img], input=f"label: dos\nstart={self.offset // SECTOR}, type={kind}\n", text=True, check=True)
        self.attach(mount=False)
        if fs == "fat32":
            sh("mkfs.vfat", "-F", "32", "-n", label, self.part)
        else:
            sh("mkfs.exfat", "-n", label, self.part)
        self.detach()
        if camera:
            with self.inside() as root:
                os.makedirs(root + "/DCIM/100CANON")
                os.makedirs(root + "/MISC")

    @property
    def part(self):
        return self.loop + "p1"

    def attach(self, mount=True, readonly=False):
        self.loop = loop(self.rig.free_reader(), self.img, readonly)
        sh("udevadm", "settle")
        # udev reads the new file system when the partition appears; ask once more, as after mkfs
        sh("udevadm", "trigger", "--action=change", "--settle", "--name-match=" + self.part)
        if mount:
            self.mount()

    def mount(self, ro=False):
        point = os.path.join(self.rig.media, self.label)
        os.makedirs(point, exist_ok=True)
        own = f"uid={self.rig.uid},gid={self.rig.gid}"
        opts = own + (",shortname=mixed,utf8=1,flush" if self.fs == "fat32" else ",iocharset=utf8") + (",ro" if ro else "")
        sh("mount", "-t", "vfat" if self.fs == "fat32" else "exfat", "-o", opts, self.part, point)
        return point

    def unmount(self, check=True):
        for line in open("/proc/self/mountinfo"):
            f = line.split()
            if self.loop and line.split(" - ")[1].split()[1] == self.part:
                sh("umount", f[4].replace("\\040", " "), check=check)

    def detach(self):
        if self.loop:
            self.unmount()
            sh("losetup", "-d", self.loop)
            self.loop = None

    def inside(self):
        """Mount it somewhere else than the app sees, as another device would (the camera, or the test)."""
        card = self

        class Inside:
            def __enter__(self):
                assert card.loop is None, "card still in the computer"
                self.loop = loop(card.rig.base + 5, card.img)
                sh("udevadm", "settle")
                self.point = os.path.join(card.rig.dir, "inside")
                os.makedirs(self.point, exist_ok=True)
                sh("mount", "-t", "vfat" if card.fs == "fat32" else "exfat", self.loop + "p1", self.point)
                return self.point

            def __exit__(self, *a):
                sh("umount", self.point)
                sh("losetup", "-d", self.loop)
        return Inside()

    def pull(self):
        """Taken out without asking, maybe with files open."""
        sh("umount", "-l", self.part)
        sh("losetup", "-d", self.loop)
        self.loop = None

    def mark(self):
        """The flags as the written guide puts them, without the app."""
        dev = loop(self.rig.base + 6, self.img)
        sh("udevadm", "settle")
        sh("python3", "-I", self.rig.reference, "--eos-develop", "--bootdisk", dev + "p1")
        sh("losetup", "-d", dev)

    def sectors(self):
        with open(self.img, "rb") as f:
            f.seek(self.offset)
            return f.read(24 * SECTOR)

    def flags(self):
        a = self.sectors()
        if self.fs == "fat32":
            at = {"EOS_DEVELOP": 71, "BOOTDISK": 92, "SCRIPT": 496}
            return {k for k, o in at.items() if a[o:o + len(k)] == k.encode()}
        at = {"EOS_DEVELOP": 130, "BOOTDISK": 122}
        return {k for k, o in at.items() if all(a[b + o:b + o + len(k)] == k.encode() for b in (0, 12 * SECTOR))}

    def reference(self, *args):
        """The sectors as edit_card_flags.py would leave them, from the ones in `base`."""
        p = os.path.join(self.rig.dir, "ref.bin")
        open(p, "wb").write(self.base)
        sh("python3", "-I", self.rig.reference, p, *args)
        return open(p, "rb").read()

    def check_reference(self, *args):
        """With no arguments: nothing changed since remember()."""
        want, got = self.reference(*args) if args else self.base, self.sectors()
        # sector 1 of FAT32 has the number of free clusters, bytes 106 and 112 of exFAT "in use" and how full it is
        moving = range(SECTOR, 2 * SECTOR) if self.fs == "fat32" else (106, 107, 112)
        diff = [(hex(i), got[i], want[i]) for i in range(len(got)) if got[i] != want[i] and i not in moving]
        assert not diff, f"not as edit_card_flags.py {args}: {diff[:20]}"

    def remember(self):
        self.base = self.sectors()

    def fsck(self):
        dev = loop(self.rig.base + 6, self.img, True)
        try:
            time.sleep(0.2)
            r = sh("fsck.vfat" if self.fs == "fat32" else "fsck.exfat", "-n", dev + "p1", check=False)
        finally:
            sh("losetup", "-d", dev)
        text = r.stdout + r.stderr
        if self.fs == "exfat":
            assert r.returncode == 0, text
        else:  # fsck.vfat notes the flags themselves (label, copy of the boot sector), nothing else may be there
            known = ("fsck.fat", "There are differences between boot", "This is mostly harmless", "Not automatically",
                     "Volume label", "Auto-copying volume label", "Leaving filesystem unchanged", "Label in boot", "Auto-removing label",
                     "There is a label", dev)
            for line in text.splitlines():
                s = line.strip()
                hexes = s and all(c in "0123456789abcdef:/, " for c in s)
                assert not s or hexes or s.startswith(known), text

    # ---- what the camera does with it

    def camera_script(self, log=SCRIPT_LOG_OK, slot=2):
        """Playback + SET. The script runs only from slot 2, with SCRIPT, both files, FAT32, up to 32 GB."""
        ok = slot == 2 and "SCRIPT" in self.flags() and self.fs == "fat32" and os.path.getsize(self.img) <= 32 << 30
        with self.inside() as root:
            ok = ok and open(root + "/script.req", "rb").read() == b"for DC_scriptdisk\n" and b"EnableBootDisk()" in open(root + "/extend.m", "rb").read()
            if ok and log is not None:
                open(root + "/BOOTFLAG.TXT", "w").write(log)
        return ok

    def camera_start(self):
        """Power on with the camera unlocked: 'ml', 'canon', or 'HANG'."""
        if "BOOTDISK" not in self.flags():
            return "canon"
        with self.inside() as root:
            if not os.path.exists(root + "/autoexec.bin") or not whole(open(root + "/autoexec.bin", "rb").read()):
                return "HANG"
            if "EOS_DEVELOP" not in self.flags():
                return "canon"
            os.makedirs(root + "/ML/SETTINGS", exist_ok=True)
            open(root + "/ML/SETTINGS/magic.cfg", "a").write("")
            return "ml"


def whole(b):
    if len(b) < 65536 or len(b) % 4:
        return False
    x = 0
    for w in struct.unpack(f"<{len(b) // 4}I", b):
        x ^= w
    return x == 0 and b"Camera   : R6\n" in b[:1024]


class Rig:
    def __init__(self, binary, zips, reference, uid=1000, port=0):
        assert os.geteuid() == 0, "run as root (only loop devices of its own images are used)"
        self.binary, self.zips, self.reference = os.path.abspath(binary), zips, os.path.abspath(reference)
        self.original = self.binary
        self.uid = self.gid = uid
        self.dir = os.path.join("/tmp", "mli-test-%d" % os.getpid())
        os.makedirs(self.dir)
        for d in ("media", "home"):
            os.makedirs(os.path.join(self.dir, d))
            os.chown(os.path.join(self.dir, d), uid, uid)
        self.media, self.home = self.dir + "/media", self.dir + "/home"
        os.chmod(self.dir, 0o755)
        self.card = None
        self.base = 100 + 10 * slot()
        self.readers = [f"/dev/loop{self.base + i}" for i in range(4)]
        self.asked, self.permission = 0, "yes"
        self.github_up, self.github_code, self.questions, self.system = True, 200, 0, ""
        self.github_open = threading.Event()  # cleared: a download waits
        self.github_open.set()
        self.latest = "0.6.3"
        self.cameras = ""  # "1": the program also knows a camera that doesn't exist (cameras/testports)
        self.extra = {}  # more zips in the newest release: name -> bytes
        self.tag = ""  # of the newest release, if it isn't "v" and the version of the zip
        self.program = {}  # the program itself in the newest release, see offer()
        self.cut = 0  # the download of the program stops after so many bytes
        self.before = None  # the files of the release that the running program is from
        self.proc = None
        self._socket()
        self._github()

    # ---- cards

    def free_reader(self):
        """The first number that isn't in use, as a system gives names to readers."""
        for n in range(self.base, self.base + 4):
            if not os.path.exists(f"/sys/block/loop{n}/loop/backing_file"):
                return n
        raise RuntimeError("no free reader")

    def insert(self, card, **kw):
        assert self.card is None
        card.attach(**kw)
        self.card = card
        return card

    def remove(self):
        card, self.card = self.card, None
        card.detach()
        return card

    # ---- root, for the app

    def _socket(self):
        path = self.dir + "/root.sock"
        s = socket.socket(socket.AF_UNIX)
        s.bind(path)
        os.chown(path, self.uid, self.uid)
        s.listen()
        for name in ("mount", "pkexec"):
            p = f"{self.dir}/{name}"
            open(p, "w").write(CLIENT % (path, name))
            os.chmod(p, 0o755)

        def serve():
            while True:
                c, _ = s.accept()
                try:
                    args = json.loads(c.makefile().readline())
                    code, err = self._root(args)
                except Exception as e:  # noqa: BLE001 - the app must see a failure, the test prints it
                    code, err = 1, f"{e}\n"
                    print("harness:", e)
                c.sendall(json.dumps({"code": code, "err": err}).encode() + b"\n")
                c.close()
        threading.Thread(target=serve, daemon=True).start()

    def _root(self, args):
        if args[0] == "mount":
            assert self.card and args[2] == self.card.part, args
            self.card.mount() if args[1] == "mount" else self.card.unmount()
            return 0, ""
        assert args[:3] == ["pkexec", "--disable-internal-agent", self.binary] and args[3] == "--card-helper", args
        self.asked += 1
        if self.permission == "slow":  # somebody types a password
            time.sleep(4)
        if self.permission == "no":
            return 126, "Error executing command as another user: Request dismissed\n"
        if self.permission == "nobody":
            return 127, "Error executing command as another user: No authentication agent found.\n"
        r = self.helper(args[2:])
        if self.permission == "lose":  # files that weren't on the card yet when it was closed
            with_files = self.card.mount()
            os.remove(with_files + "/ML/modules/lua.mo")
            os.truncate(with_files + "/ML/fonts/argnor23.rbf", 4096)
            self.card.unmount()
        return r

    def helper(self, cmd):
        r = subprocess.run(cmd, env={"PATH": "/usr/sbin:/usr/bin:/sbin:/bin", "MLI_TEST_DISK": ",".join(self.readers), "MLI_TEST_CAMERAS": self.cameras}, capture_output=True, text=True)
        return r.returncode, r.stderr

    # ---- GitHub

    def zip(self, version):
        return os.path.join(self.zips, f"magiclantern-eosr-R6-1.9.0-v{version}.zip")

    def files(self, version):
        z = zipfile.ZipFile(self.zip(version))
        return {n: z.read(n) for n in z.namelist() if not n.endswith("/")}

    def _github(self):
        rig = self

        class H(http.server.BaseHTTPRequestHandler):
            def log_message(self, *a):
                pass

            def do_GET(self):
                rig.questions += 1
                if not rig.github_up or rig.github_code != 200:
                    self.send_error(503 if not rig.github_up else rig.github_code)
                    return
                zips = {os.path.basename(rig.zip(rig.latest)): open(rig.zip(rig.latest), "rb").read(), **rig.extra, **rig.program}
                tag, length = rig.tag or "v" + rig.latest, None
                data = zips.get(self.path.split("/")[-1], b"") if "/releases/download/" + tag + "/" in self.path else b""

                def listing(tag, files):
                    return json.dumps({"tag_name": tag, "assets": [{"name": n, "state": "uploaded", "size": len(z), "digest": "sha256:" + sha(z),
                                       "browser_download_url": f"{rig.github}/releases/download/{tag}/{n}"} for n, z in files.items()]}).encode()
                if self.path == "/releases/latest":
                    data = listing(tag, zips)
                elif self.path.startswith("/releases/tags/"):
                    if rig.before is None:
                        self.send_error(404)
                        return
                    data = listing(self.path.split("/")[-1], rig.before)
                elif self.path.startswith("/tags"):
                    data = json.dumps([{"name": "v" + rig.latest, "commit": {"sha": {"0.6.2": "5367574b6", "0.6.3": "e096932f9"}[rig.latest].ljust(40, "0")}}]).encode()
                else:
                    rig.github_open.wait(60)
                    length = len(data)
                    if rig.cut and self.path.endswith(ASSET):
                        data = data[:rig.cut]
                self.send_response(200)
                self.send_header("Content-Length", str(length or len(data)))
                self.end_headers()
                self.wfile.write(data)
        srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H)
        self.github = f"http://127.0.0.1:{srv.server_port}"
        threading.Thread(target=srv.serve_forever, daemon=True).start()

    # ---- the program itself

    def offer(self, version="0.10.0", tag=None, sums=None, **files):
        """The newest release has this version of the program."""
        out = io.BytesIO()
        with tarfile.open(fileobj=out, mode="w:gz", compresslevel=1) as t:
            i = tarfile.TarInfo(PROGRAM)
            i.mode, data = 0o755, open(f"{self.original}-{version}", "rb").read()
            i.size = len(data)
            t.addfile(i, io.BytesIO(data))
        tgz = out.getvalue()
        self.tag = tag or "v" + version
        self.program = {ASSET: tgz, "SHA256SUMS.txt": (sums or f"{sha(tgz)}  {ASSET}\n").encode()}

    def own_copy(self, version="0.9.0"):
        """The user's own program, in a folder of theirs."""
        folder = self.home + "/My programs"
        shutil.rmtree(folder, ignore_errors=True)
        os.makedirs(folder)
        self.binary = f"{folder}/{PROGRAM}"
        shutil.copy(f"{self.original}-{version}", self.binary)
        os.chmod(self.binary, 0o755)
        for p in (folder, self.binary):
            os.chown(p, self.uid, self.uid)
        return folder

    def version(self):
        try:
            return self.get("info")["version"]
        except OSError:
            return ""

    def taken_over(self, version="0.10.0"):
        """Wait for the new program at the address of the old one, which must end."""
        end = time.time() + 20
        while self.version() != version:
            assert time.time() < end, self.get("job")
            time.sleep(0.05)
        assert self.proc.wait(5) == 0
        self.proc = Running(self.binary)

    # ---- the app

    def start(self, root=False):
        assert self.proc is None
        uid = 0 if root else self.uid
        self.fault = self.home + "/fault"
        env = {"PATH": "/usr/bin:/bin", "HOME": self.home, "XDG_CONFIG_HOME": self.home + "/.config", "MLI_TEST_DISK": ",".join(self.readers),
               "MLI_TEST_MOUNT": self.dir + "/mount", "MLI_TEST_PKEXEC": self.dir + "/pkexec", "MLI_TEST_API": self.github, "MLI_TEST_FAULT": self.fault,
               "MLI_TEST_SYSTEM": self.system, "MLI_TEST_CAMERAS": self.cameras}
        os.makedirs(self.home + "/.config", exist_ok=True)
        os.chown(self.home + "/.config", uid, uid)
        self.run = lambda: subprocess.Popen([self.binary, "--no-browser"], env=env, user=uid, group=uid, extra_groups=[],
                                            stdout=subprocess.PIPE, text=True, cwd="/")
        self.proc = self.run()
        self.url = self.proc.stdout.readline().strip()
        assert self.url.startswith("http://127.0.0.1:"), self.url

    def stop(self):
        if self.proc:
            self.post("quit", {})
            assert self.proc.wait(5) == 0
            self.proc = None

    def get(self, path):
        with urllib.request.urlopen(self.url + "api/" + path, timeout=60) as r:
            return r.read().decode() if path == "log" else json.load(r)

    def post(self, path, body):
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        req = urllib.request.Request(self.url + "api/" + path, data, {"X-Card-Installer": "1"})
        with urllib.request.urlopen(req, timeout=60) as r:
            return json.load(r)

    def see(self, **want):
        """Wait until the app sees one card like this."""
        end = time.time() + 15
        while time.time() < end:
            r = self.get("cards")
            c = r["cards"]
            if all(v["state"] != "loading" for v in r["releases"].values()) and len(c) == 1 and all(c[0][k] == v for k, v in want.items()):
                return c[0]
            time.sleep(0.2)
        raise AssertionError(f"wanted {want}, got {r}")

    def see_none(self):
        end = time.time() + 10
        while self.get("cards")["cards"]:
            assert time.time() < end, "card still there"
            time.sleep(0.2)

    def job(self, kind, card, force=False, during=None, port="R6.190"):
        self.post("job", {"type": kind, "card": card["id"], "port": port, "force": force})
        end = time.time() + 120
        while time.time() < end:
            j = self.get("job")
            if j["state"] != "run":
                return j
            if during:
                during(j)
            time.sleep(0.02)
        raise AssertionError(f"job never ends: {j}")

    def close(self):
        self.github_open.set()
        try:
            self.stop()
        except (urllib.error.URLError, OSError) as e:
            print("stop:", e)
            self.proc.kill()
        if self.card:
            self.remove()
        for line in sh("losetup", "-a").stdout.splitlines():
            if self.dir in line:
                print("left attached:", line)
                sh("umount", line.split(":")[0] + "p1", check=False)
                sh("losetup", "-d", line.split(":")[0])
        shutil.rmtree(self.dir)


class Running:
    """A program that we haven't started ourselves, as far as the tests need it."""

    def __init__(self, path):
        mine = [int(p) for p in os.listdir("/proc") if p.isdigit() and self.exe(p) == path]
        assert len(mine) == 1, f"{len(mine)} programs run from {path}"
        self.pid, self.path = mine[0], path

    @staticmethod
    def exe(pid):
        try:
            return os.readlink(f"/proc/{pid}/exe").removesuffix(" (deleted)")
        except OSError:
            return ""

    def poll(self):
        return None if self.exe(self.pid) == self.path else 0

    def wait(self, limit=10):
        end = time.time() + limit
        while self.poll() is None:
            assert time.time() < end, "still running"
            time.sleep(0.05)
        return 0

    def kill(self):
        if self.poll() is None:
            os.kill(self.pid, 9)


def made_up_release(camera, firmware, commit, seed):
    """A small release for a camera that doesn't exist, as internal/mltest makes them."""
    rnd = random.Random(seed)
    auto = bytearray(rnd.randbytes(80 << 10))
    text = f"\n\nMagic Lantern 2027-01-01.{camera}.{firmware}\nCamera   : {camera}\nFirmware : {firmware}\nCommit: {commit} x\nBuilt on : 2027-01-01 15:48:56 by x@y\n\n\0".encode()
    auto[64:64 + len(text)] = text
    files = {"autoexec.bin": bytes(auto), f"ML/modules/{camera}_{firmware}.sym": rnd.randbytes(3000), "ML/modules/lua.mo": rnd.randbytes(70000),
             "ML/fonts/term12.rbf": rnd.randbytes(1780)}
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w") as z:
        for n, b in files.items():
            z.writestr(n, b)
    return out.getvalue(), files


def slot():
    """A number no other test has now: the lock goes away with this process."""
    for n in range(15):
        f = open(f"/tmp/mli-slot{n}", "w")
        try:
            fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            continue
        slots.append(f)
        return n
    raise RuntimeError("too many tests at once")


slots = []


def sha(b):
    return hashlib.sha256(b).hexdigest()


def main_args():
    if len(sys.argv) < 4:
        sys.exit("usage (as root): %s <test binary> <folder with release zips> <edit_card_flags.py> [user number]" % sys.argv[0])
    return sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4]) if len(sys.argv) > 4 else 1000
