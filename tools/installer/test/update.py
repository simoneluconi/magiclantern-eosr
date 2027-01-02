#!/usr/bin/env python3
"""The program replaces itself: the real published packages on Windows, Mac and Linux, with a stand-in for GitHub.
No card and no window is needed. Two builds for the tests, an old and a new version:

  GOFLAGS=-tags=testdevices go run ./build 0.9.0   and then rename dist to old
  GOFLAGS=-tags=testdevices go run ./build 0.10.0  and then rename dist to new
  python3 test/update.py old new

The private folder of the program is another one during the test, except on a Mac: there it's the user's own.
"""
import contextlib
import hashlib
import http.server
import json
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
import threading
import time
import urllib.error
import urllib.request

MAC, WINDOWS = sys.platform == "darwin", os.name == "nt"
NAME = "Magic-Lantern-Installer"
ASSET = NAME + ("-Mac.zip" if MAC else "-Windows.exe" if WINDOWS else "-Linux.tar.gz")
old, new = [os.path.abspath(a) for a in sys.argv[1:3]]


def read(name):
    with open(name, "rb") as f:
        return f.read()


def sha(b):
    return hashlib.sha256(b).hexdigest()


class GitHub:
    def __init__(self):
        self.tag, self.cut, self.questions = "v0.10.0", 0, 0
        self.files = {n: read(f"{new}/{n}") for n in (ASSET, "SHA256SUMS.txt")}
        hub = self

        class H(http.server.BaseHTTPRequestHandler):
            def log_message(self, *a):
                pass

            def do_GET(self):
                hub.questions += 1
                name = self.path.split("/")[-1]
                if self.path == "/releases/latest":
                    data = json.dumps({"tag_name": hub.tag, "assets": [{"name": n, "state": "uploaded", "size": len(b), "digest": "sha256:" + sha(b),
                                       "browser_download_url": f"{hub.url}/releases/download/{hub.tag}/{n}"} for n, b in hub.files.items()]}).encode()
                elif self.path == f"/releases/download/{hub.tag}/{name}":
                    data = hub.files[name]
                else:
                    self.send_error(404)
                    return
                self.send_response(200)
                self.send_header("Content-Length", str(len(data)))
                self.end_headers()
                self.wfile.write(data[:hub.cut] if hub.cut and name == ASSET else data)
        srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H)
        self.url = f"http://127.0.0.1:{srv.server_port}"
        threading.Thread(target=srv.serve_forever, daemon=True).start()


def unpack(folder, to):
    """The package as a user opens it, maybe with another name."""
    if MAC:
        with tempfile.TemporaryDirectory() as t:
            subprocess.run(["ditto", "-x", "-k", f"{folder}/{ASSET}", t], check=True)
            subprocess.run(["ditto", f"{t}/Magic Lantern Installer.app", to], check=True)
    elif WINDOWS:
        shutil.copy(f"{folder}/{ASSET}", to)
    else:
        with tarfile.open(f"{folder}/{ASSET}") as t, open(to, "wb") as f:
            f.write(t.extractfile(NAME).read())
        os.chmod(to, 0o755)


def content(path):
    if not MAC:
        return sha(read(path))
    return {os.path.relpath(os.path.join(d, n), path): (sha(read(os.path.join(d, n))), os.stat(os.path.join(d, n)).st_mode & 0o777) for d, _, ns in os.walk(path) for n in ns}


class Program:
    def __init__(self, hub, folder, data, name=None):
        self.hub, self.folder, self.data = hub, folder, data
        self.path = os.path.join(folder, name or ("My installer.app" if MAC else "My installer.exe" if WINDOWS else "My installer"))
        self.exe = self.path + "/Contents/MacOS/installer" if MAC else self.path
        self.fault = os.path.join(data, "fault")
        os.makedirs(folder, exist_ok=True)
        unpack(old, self.path)
        self.proc = None

    def start(self):
        env = {**os.environ, "MLI_TEST_API": self.hub.url, "MLI_TEST_FAULT": self.fault, "MLI_TEST_DISK": "none"}
        if not MAC:
            env.update(APPDATA=self.data, XDG_CONFIG_HOME=self.data)
        self.proc = subprocess.Popen([self.exe, "--no-browser"], stdout=subprocess.PIPE, text=True, env=env)
        self.url = self.proc.stdout.readline().strip()
        assert self.url.startswith("http://127.0.0.1:"), self.url
        return self

    def call(self, path, body=None):
        r = urllib.request.Request(self.url + "api/" + path, None if body is None else json.dumps(body).encode(), {"X-Card-Installer": "1"})
        with urllib.request.urlopen(r, timeout=20) as a:
            return a.read().decode() if path == "log" else json.load(a)

    def version(self):
        try:
            return self.call("info")["version"]
        except OSError:
            return ""

    def offered(self):
        end = time.time() + 15
        while time.time() < end:
            v = self.call("cards")["program"]
            if v:
                return v
            time.sleep(0.1)
        raise AssertionError("nothing offered\n" + self.call("log"))

    def update(self):
        """The version that answers in the end, and the job if it failed."""
        began = time.time()
        self.call("program", {})
        while time.time() < began + 120:
            try:
                j = self.call("job")
                if j and j["state"] != "run":
                    print(f"   {time.time() - began:.1f} s, {j['problem']}")
                    return "0.9.0", j
            except OSError:
                pass
            if self.version() == "0.10.0":
                print(f"   {time.time() - began:.1f} s, updated")
                return "0.10.0", None
            time.sleep(0.05)
        raise AssertionError("it never ends")

    def quit(self):
        self.call("quit", {})
        end = time.time() + 10
        while self.version():
            assert time.time() < end, "still there"
            time.sleep(0.1)
        if self.proc:
            self.proc.wait(10)

    def private(self):
        return os.path.join(os.path.expanduser("~/Library/Application Support") if MAC else self.data, "ML-R6-card-installer")

    def clean(self):
        """Nothing left of the update."""
        end = time.time() + 20
        while True:
            a, b = os.listdir(self.folder), [n for n in os.listdir(self.private()) if n.startswith(("handoff", "update"))]
            if a == [os.path.basename(self.path)] and not b:
                return
            assert time.time() < end, f"left: {a} {b}"
            time.sleep(0.2)


@contextlib.contextmanager
def no_writing(folder):
    if WINDOWS:
        subprocess.run(["icacls", folder, "/deny", "*S-1-1-0:(WD,AD,DC)"], check=True, capture_output=True)
    else:
        os.chmod(folder, 0o555)
    try:
        yield
    finally:
        if WINDOWS:
            subprocess.run(["icacls", folder, "/remove:d", "*S-1-1-0"], check=True, capture_output=True)
        else:
            os.chmod(folder, 0o755)


@contextlib.contextmanager
def another_disk(folder, fs):
    """A disk image: there a Mac may not be able to change two folders in one step."""
    img, point = f"{folder}/{fs}.dmg", f"{folder}/{fs}"
    os.makedirs(point)
    subprocess.run(["hdiutil", "create", "-size", "200m", "-fs", fs, "-volname", "other", img], check=True, capture_output=True)
    subprocess.run(["hdiutil", "attach", "-nobrowse", "-mountpoint", point, img], check=True, capture_output=True)
    try:
        yield point
    finally:
        for _ in range(10):
            if subprocess.run(["hdiutil", "detach", "-force", point], capture_output=True).returncode == 0:
                break
            time.sleep(1)


def good(p, hub, again=True):
    unpack(new, reference := p.folder + "-new" + (".app" if MAC else ""))
    p.start()
    assert p.offered() == "0.10.0" and p.version() == "0.9.0"
    url, before = p.url, p.proc
    got, j = p.update()
    assert got == "0.10.0", p.call("log")
    assert before.wait(10) == 0, "the old one"
    p.proc = None
    assert content(p.path) == content(reference), "not the files of the new version"
    shutil.rmtree(reference) if MAC else os.remove(reference)
    p.clean()
    assert p.call("info")["version"] == "0.10.0" and p.url == url
    print("   the new one says:", p.call("log").strip().replace("\n", "\n      "))
    if MAC:
        r = subprocess.run(["codesign", "--verify", "--deep", "--strict", p.path], capture_output=True, text=True)
        assert r.returncode == 0, r.stderr
        x = subprocess.run(["xattr", "-lr", p.path], capture_output=True, text=True).stdout
        assert "quarantine" not in x, x
        print("   started as:", subprocess.run(["ps", "-axo", "pid,ppid,command"], capture_output=True, text=True).stdout.split(p.path)[0].splitlines()[-1], "...")
    if WINDOWS:
        assert not os.path.exists(p.path + ":Zone.Identifier"), "marked as downloaded"
    if again:  # the next start is a normal one
        p.quit()
        p.start()
        time.sleep(1)
        assert p.version() == "0.10.0" and p.call("cards")["program"] == ""
        p.clean()
    p.quit()


def main():
    hub = GitHub()
    with tempfile.TemporaryDirectory() as t:
        t = os.path.realpath(t)
        data = os.path.join(t, "data")
        os.makedirs(data)
        print("== a good update")
        p = Program(hub, os.path.join(t, "My programs"), data)
        if MAC:  # as after a download that the user has moved and allowed
            subprocess.run(["xattr", "-w", "-r", "com.apple.quarantine", "01c3;00000000;Safari;", p.path], check=True)
        if WINDOWS:
            with open(p.path + ":Zone.Identifier", "w") as f:
                f.write("[ZoneTransfer]\nZoneId=3\n")
        good(p, hub)
        if MAC:
            for fs in ("HFS+", "ExFAT"):
                print("== on a disk with", fs)
                with another_disk(t, fs) as point:
                    good(Program(hub, os.path.join(point, "apps"), data), hub, again=False)

        print("== what goes wrong leaves the old one, at the same address")
        p = Program(hub, os.path.join(t, "Others"), data)
        was = content(p.path)
        p.start()
        assert p.offered() == "0.10.0"

        def bad(what, code):
            print("  ", what)
            got, j = p.update()
            assert got == "0.9.0" and j["problem"] and j["problem"]["code"] == code, (what, j, p.call("log"))
            assert p.version() == "0.9.0" and content(p.path) == was, what
        whole = dict(hub.files)
        hub.files["SHA256SUMS.txt"] = whole["SHA256SUMS.txt"].replace(b"a", b"b")
        bad("another checksum", "update-download")
        hub.files = dict(whole)
        hub.cut = 100000
        bad("the download stops", "update-download")
        hub.cut = 0
        with no_writing(p.folder):
            bad("a folder that can't be written", "update-place")
        if WINDOWS:
            with open(p.path, "rb"):  # Python doesn't let others rename a file it has open
                bad("another program has the file open", "update-place")
        for step in ("takeover start", "takeover listen"):
            with open(p.fault, "w") as f:
                f.write(step)
            bad("the new one fails: " + step, "update-place")
            assert not os.path.exists(p.fault), "never got to " + step
        p.clean()
        got, _ = p.update()
        assert got == "0.10.0", p.call("log")
        p.proc.wait(10)
        p.proc = None
        p.clean()
        p.quit()

        if MAC:
            print("== from the temporary place of a Mac")
            p = Program(hub, os.path.join(t, "AppTranslocation", "0123", "d"), data).start()
            assert p.offered() == "0.10.0"
            _, j = p.update()
            assert j["problem"]["code"] == "update-moved", j
            p.quit()
    print("ALL OK")


main()
