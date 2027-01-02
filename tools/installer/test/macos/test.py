#!/usr/bin/env python3
"""Tests on a Mac, on disk images made here. Nothing else is written, and no other disk is touched.

  GOOS=darwin go build -tags testdevices -o mli-test .          (on any system)
  python3 test/macos/test.py <mli-test> <folder with the v0.6.2 and v0.6.3 zips> testdata/edit_card_flags.py <Magic-Lantern-Installer-Mac.zip> [--ask]

Without --ask no window opens: the system gives the devices of disk images to the user who attached them.
With --ask the devices are given to root first (sudo), so that the app has to ask for the password as with a real
card: somebody must sit at the Mac, type it, and see what the windows say.
"""
import hashlib
import json
import os
import plistlib
import subprocess
import sys
import tempfile
import time
import urllib.request
import zipfile

SECTOR = 512
ask = "--ask" in sys.argv
binary, zips, reference, release = [os.path.abspath(a) for a in sys.argv[1:] if not a.startswith("--")]


def sh(*cmd, check=True):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if check and r.returncode:
        raise RuntimeError(f"{cmd}: {r.stdout}{r.stderr}")
    return r


def zip_files(version):
    z = zipfile.ZipFile(f"{zips}/magiclantern-eosr-R6-1.9.0-v{version}.zip")
    return {n: z.read(n) for n in z.namelist() if not n.endswith("/")}


class Image:
    def __init__(self, folder, name, size, fs):
        self.img, self.fs, self.disk = f"{folder}/{name}.img", fs, None
        # made in one go by the system, and small: on macOS 15 on Intel large or sparse ones couldn't be mounted
        self.img = f"{folder}/{name}.dmg"
        sh("hdiutil", "create", "-size", f"{size // SECTOR}b", "-fs", "MS-DOS FAT32" if fs == "FAT32" else "ExFAT", "-layout", "MBRSPUD",
           "-volname", "EOS_DIGITAL", self.img)
        self.attach()
        self.offset = plistlib.loads(sh("diskutil", "info", "-plist", self.disk + "s1").stdout.encode())["PartitionMapPartitionOffset"]
        os.makedirs(self.mount() + "/DCIM/100CANON")
        self.detach()

    def attach(self, mount=True):
        out = sh("hdiutil", "attach", *([] if mount else ["-nomount"]), self.img).stdout
        self.disk = out.split()[0]
        assert self.disk.startswith("/dev/disk"), out
        info = plistlib.loads(sh("hdiutil", "info", "-plist").stdout.encode())
        mine = [i for i in info["images"] if os.path.realpath(i["image-path"]) == os.path.realpath(self.img)]
        assert len(mine) == 1 and any(e["dev-entry"] == self.disk for e in mine[0]["system-entities"]), "not our image"
        open(binary + ".testdisk", "w").write(self.disk.removeprefix("/dev/"))
        if ask and mount:
            sh("sudo", "chown", "root:operator", *(f"/dev/{r}{self.disk[5:]}{p}" for r in ("", "r") for p in ("", "s1")))

    def mount(self):
        said = ""
        for i in range(100):
            m = plistlib.loads(sh("diskutil", "info", "-plist", self.disk + "s1").stdout.encode()).get("MountPoint")
            if m:
                return m
            if i % 20 == 19:
                r = sh("diskutil", "mount", self.disk + "s1", check=False)
                said = (r.stdout + r.stderr).strip()
            time.sleep(0.2)
        raise RuntimeError("not mounted: " + said)

    def detach(self, force=False):
        if self.disk and os.path.exists(self.disk):
            for left in range(9, -1, -1):  # the system may still be looking at a new disk
                if sh("hdiutil", "detach", self.disk, *(["-force"] if force else []), check=left == 0).returncode == 0:
                    break
                time.sleep(1)
        self.disk = None

    def sectors(self):
        """Read from the device, with nothing mounted: the user who attached an image may."""
        self.attach(mount=False)
        try:
            with open(f"/dev/r{self.disk[5:]}s1", "rb", buffering=0) as f:
                return f.read(24 * SECTOR)
        finally:
            self.detach()


class App:
    def __init__(self):
        self.fault = binary + ".fault"
        self.proc = subprocess.Popen([binary, "--no-browser"], stdout=subprocess.PIPE, text=True, env={**os.environ, "MLI_TEST_FAULT": self.fault})
        self.url = self.proc.stdout.readline().strip()

    def call(self, path, body=None):
        data = None if body is None else body if isinstance(body, bytes) else json.dumps(body).encode()
        with urllib.request.urlopen(urllib.request.Request(self.url + "api/" + path, data, {"X-Card-Installer": "1"}), timeout=300) as r:
            return r.read().decode() if path == "log" else json.load(r)

    def see(self, **want):
        end = time.time() + 30
        while time.time() < end:
            c = self.call("cards")["cards"]
            if len(c) == 1 and all(c[0][k] == v for k, v in want.items()):
                return c[0]
            time.sleep(0.5)
        raise AssertionError(f"wanted {want}, got {c}")

    def job(self, kind, card, force=False, at="", do=None):
        """do() is called when the copy gets to the step that starts with `at`."""
        if at:
            open(self.fault, "w").write("each")
        self.call("job", {"type": kind, "card": card["id"], "port": "R6.190", "force": force})
        while True:
            if at and os.path.exists(self.fault + ".paused"):
                if do and open(self.fault + ".paused").read().startswith(at):
                    os.remove(self.fault)
                    do()
                    do = None
                os.remove(self.fault + ".paused")
                continue
            j = self.call("job")
            if j["state"] != "run":
                print("  ", kind, j["state"], j["problem"] or "", "ejected" if j["ejected"] else "NOT EJECTED")
                return j
            time.sleep(0.01 if at else 0.1)


def check_reference(image, before, *args):
    p = image.img + ".ref"
    open(p, "wb").write(before)
    sh("python3", "-I", reference, p, *args)
    want, got = open(p, "rb").read(), image.sectors()
    moving = range(SECTOR, 2 * SECTOR) if image.fs == "FAT32" else (106, 107, 112)
    diff = [(hex(i), got[i], want[i]) for i in range(len(got)) if got[i] != want[i] and i not in moving]
    assert not diff, f"not as edit_card_flags.py: {diff[:20]}"


def check_files(image, version):
    image.attach()
    root = image.mount()
    for n, b in zip_files(version).items():
        assert open(f"{root}/{n}", "rb").read() == b, n
    print("  ", sh("diskutil", "verifyVolume", image.disk + "s1", check=False).stdout.strip().splitlines()[-1])
    return root


def bundle(folder):
    """The app as people download it."""
    sh("ditto", "-x", "-k", release, folder)
    app = folder + "/Magic Lantern Installer.app"
    print(sh("codesign", "--verify", "--deep", "--strict", "--verbose=4", app).stderr)
    print(sh("codesign", "-dvv", app).stderr)
    exe = app + "/Contents/MacOS/installer"
    print("version:", sh(exe, "--version").stdout.strip(), "|", sh("lipo", "-archs", exe).stdout.strip())
    if sh("arch", "-x86_64", "true", check=False).returncode == 0:
        print("as Intel:", sh("arch", "-x86_64", exe, "--version").stdout.strip())
    # as after a download: must be "rejected" for the missing developer signature, not as damaged
    sh("xattr", "-w", "com.apple.quarantine", "0083;00000000;Safari;", app)
    r = sh("spctl", "--assess", "--type", "execute", "-vv", app, check=False)
    print("Gatekeeper:", (r.stdout + r.stderr).strip())


def main():
    with tempfile.TemporaryDirectory() as folder:
        print("== the bundle")
        bundle(folder)
        images = []
        app = App()
        try:
            print("== first time, FAT32")
            small = Image(folder, "small", 5 * 10**8, "FAT32")
            images.append(small)
            before = small.sectors()
            app.call("zip", open(f"{zips}/magiclantern-eosr-R6-1.9.0-v0.6.2.zip", "rb").read())
            small.attach()
            j = app.job("unlock", app.see(kind="plain", refuse="", refuseUnlock=""))
            assert j["state"] == "ok", app.call("log")
            small.detach()
            check_reference(small, before, "--script")
            small.attach()
            open(small.mount() + "/BOOTFLAG.TXT", "w").write("fw signature: 0xe95feb0e (expected 0xe95feb0e)\nEnableBootDisk() called\n")
            j = app.job("install", app.see(bootflag="ok"))
            assert j["state"] == "ok", app.call("log")
            small.detach()
            check_reference(small, before, "--eos-develop", "--bootdisk")
            root = check_files(small, "0.6.2")
            os.makedirs(root + "/ML/SETTINGS", exist_ok=True)
            open(root + "/ML/SETTINGS/magic.cfg", "w").write("mine")

            print("== update, no question")
            app.call("zip", open(f"{zips}/magiclantern-eosr-R6-1.9.0-v0.6.3.zip", "rb").read())
            j = app.job("install", app.see(kind="ml", version="0.6.2", flags="on"))
            assert j["state"] == "ok" and not j["marked"], app.call("log")
            small.detach()
            root = check_files(small, "0.6.3")
            assert open(root + "/ML/SETTINGS/magic.cfg").read() == "mine"

            print("== repair")
            os.remove(root + "/autoexec.bin")
            j = app.job("install", app.see(kind="broken"))
            assert j["state"] == "ok", app.call("log")
            small.detach()
            check_files(small, "0.6.3")
            small.detach()

            print("== another card, exFAT")
            large = Image(folder, "large", 10**9, "exFAT")
            images.append(large)
            before = large.sectors()
            large.attach()
            j = app.job("install", app.see(kind="plain", refuse=""))
            assert j["state"] == "ok", app.call("log")
            large.detach()
            check_reference(large, before, "--eos-develop", "--bootdisk")
            check_files(large, "0.6.3")
            large.detach()

            print("== another card takes its place in the middle")
            mine, other = Image(folder, "mine", 5 * 10**8, "FAT32"), Image(folder, "other", 5 * 10**8, "FAT32")
            images += [mine, other]
            want = other.sectors()
            mine.attach()

            def swap():
                mine.detach(force=True)
                other.attach()
                other.mount()
            j = app.job("install", app.see(kind="plain", refuse=""), at="move ML/", do=swap)
            assert j["state"] == "error" and j["problem"]["code"] in ("card-changed", "card-gone"), app.call("log")
            app.see(kind="plain", empty=True)
            root = other.mount()
            assert not os.path.exists(root + "/ML") and not os.path.exists(root + "/autoexec.bin"), os.listdir(root)
            other.detach()
            got = other.sectors()
            assert [i for i in range(len(got)) if got[i] != want[i] and i not in range(SECTOR, 2 * SECTOR)] in ([], [65]), "first sectors"
            mine.attach()
            j = app.job("install", app.see(kind="broken"))
            assert j["state"] == "ok", app.call("log")
            check_files(mine, "0.6.3")
            mine.detach()
            print(app.call("log"))
            print("ALL OK")
        finally:
            app.proc.kill()
            for i in images:
                i.detach()
            for n in (".testdisk", ".fault", ".fault.paused"):
                if os.path.exists(binary + n):
                    os.remove(binary + n)


assert sys.platform == "darwin", "only on a Mac"
print("program", hashlib.sha256(open(binary, "rb").read()).hexdigest(), "macOS", sh("sw_vers", "-productVersion").stdout.strip())
main()
