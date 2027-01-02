"""The app on test cards, for a browser (test/ui/ui.mjs): prints the address of the page and of a small control
interface. POST /do with {"cmd": ...} changes what is in the reader, does what the camera would do, and so on.
The programs are made with test/linux/build.sh."""
import base64
import http.server
import json
import os
import sys
import threading

import harness
from harness import SCRIPT_LOG_BAD, SCRIPT_LOG_OK, Card, Rig, made_up_release, main_args


class Table:
    def __init__(self, rig):
        self.rig, self.cards = rig, {}

    def make(self, name, gb, fs, version=None, files=(), flags=False, **kw):
        card = Card(self.rig, name, gb, fs, **kw)
        with card.inside() as root:
            if version:
                for n, b in self.rig.files(version).items():
                    os.makedirs(os.path.dirname(f"{root}/{n}"), exist_ok=True)
                    open(f"{root}/{n}", "wb").write(b)
            for n in files:
                os.makedirs(os.path.dirname(f"{root}/{n}"), exist_ok=True)
                open(f"{root}/{n}", "wb").write(b"x")
        if flags:
            card.mark()
        self.cards[name] = card

    def do(self, q):
        rig, cmd = self.rig, q["cmd"]
        if cmd == "insert":
            rig.insert(self.cards[q["card"]], **({"mount": False, "readonly": True} if q.get("locked") else {}))
        elif cmd == "remove":
            rig.remove()
        elif cmd == "script":
            log = {"ok": SCRIPT_LOG_OK, "mismatch": SCRIPT_LOG_BAD, "partial": "", "none": None}[q["log"]]
            return self.cards[q["card"]].camera_script(log)
        elif cmd == "power":
            return self.cards[q["card"]].camera_start()
        elif cmd == "edit":  # change files on a card that isn't in the reader
            with self.cards[q["card"]].inside() as root:
                for n in q.get("delete", []):
                    os.remove(f"{root}/{n}")
                for n, t in q.get("write", {}).items():
                    open(f"{root}/{n}", "w").write(t)
        elif cmd == "set":
            for k, v in q["values"].items():
                setattr(rig, k, v)
        elif cmd == "fault":
            open(rig.fault, "w").write(q["step"])
            os.chown(rig.fault, rig.uid, rig.uid)
        elif cmd == "restart":
            if rig.proc and rig.proc.poll() is None:
                rig.proc.kill()
                rig.proc.wait()
            rig.proc = None
            rig.start()
            return rig.url
        elif cmd == "program":  # the user's own copy of version 0.9.0, and a release with this one; or as before
            if q.get("version"):
                folder = rig.own_copy()
                rig.offer(q["version"])
                os.chmod(folder, 0o555 if q.get("locked") else 0o755)
            else:
                rig.binary, rig.program, rig.tag = rig.original, {}, ""
        elif cmd == "taken-over":
            rig.taken_over()
        elif cmd == "downloads":
            rig.github_open.clear() if q["wait"] else rig.github_open.set()
        elif cmd == "zip":
            return base64.b64encode(open(rig.zip(q["version"]), "rb").read()).decode()
        elif cmd == "asked":
            return rig.asked
        elif cmd == "end":
            threading.Thread(target=self.server.shutdown).start()
        else:
            raise ValueError(cmd)


def main():
    rig = Rig(*main_args()[:3], main_args()[3])
    try:
        t = Table(rig)
        small = ("DCIM/100CANON/IMG_0001.CR3",)
        t.make("small", 16, "fat32")
        t.make("sdxc", 128, "exfat")
        t.make("photos", 64, "exfat", files=small)
        t.make("old", 64, "exfat", "0.6.2", ("ML/SETTINGS/magic.cfg",) + small, flags=True)
        t.make("new", 64, "exfat", "0.6.3", ("ML/SETTINGS/magic.cfg",), flags=True)
        t.make("broken", 64, "exfat", "0.6.2", ("ML/SETTINGS/magic.cfg",), flags=True)
        zip100, files100 = made_up_release("X1", "100", "e096932f9", 5)
        zip110, _ = made_up_release("X1", "110", "e096932f9", 6)
        rig.extra = {"magiclantern-test-X1-1.0.0-v0.1.zip": zip100, "magiclantern-test-X1-1.1.0-v0.2.zip": zip110}
        t.make("x1", 64, "exfat", files=small)
        t.make("usb", 8, "fat32", label="DATA", camera=False, files=("letter.txt",))
        t.do({"cmd": "edit", "card": "broken", "delete": ["autoexec.bin"]})

        class H(http.server.BaseHTTPRequestHandler):
            def log_message(self, *a):
                pass

            def do_POST(self):
                q = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
                try:
                    code, out = 200, t.do(q)
                except Exception as e:  # noqa: BLE001 - goes to the test
                    code, out = 500, f"{type(e).__name__}: {e}"
                body = json.dumps(out).encode()
                self.send_response(code)
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
        t.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H)
        print(json.dumps({"control": f"http://127.0.0.1:{t.server.server_port}/do"}), flush=True)
        t.server.serve_forever()
    finally:
        if rig.proc and rig.proc.poll() is None:
            rig.proc.kill()
        rig.proc = None
        rig.close()


if __name__ == "__main__":
    sys.dont_write_bytecode = True
    main()
