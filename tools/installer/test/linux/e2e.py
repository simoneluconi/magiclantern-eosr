"""The flows from start to end, through the app's own HTTP interface, on loop devices. See harness.py."""
import os
import pwd
import socket
import subprocess
import sys
import time
import urllib.error
import urllib.request

from harness import ASSET, SCRIPT_LOG_BAD, Card, Rig, Running, made_up_release, main_args, sh, sha, whole

OURS = {"autoexec.bin", "ML/installer.json"}
USERS = {"DCIM/100CANON/IMG_0001.CR3": os.urandom(300000), "MISC/note.txt": b"mine", "ML/SETTINGS/magic.cfg": b"my settings\n",
         "ML/SETTINGS/LUA.EN": b"", "ML/LOGS/CRASH00.LOG": b"log", "ML/cropmks/mine.bmp": b"frame", "ML/scripts/mine.lua": b"script",
         "ML/modules/mine.mo": b"module", "holiday.txt": b"x"}


def put(root, files):
    for n, b in files.items():
        os.makedirs(os.path.dirname(f"{root}/{n}"), exist_ok=True)
        open(f"{root}/{n}", "wb").write(b)


def read_all(root):
    out = {}
    for d, _, names in os.walk(root):
        for n in names:
            p = os.path.join(d, n)
            out[os.path.relpath(p, root)] = open(p, "rb").read()
    return out


def check_content(card, rig, version, extra=()):
    """Exactly the release, the user's files, and our note: nothing missing, nothing left behind."""
    with card.inside() as root:
        have = read_all(root)
    want = rig.files(version)
    for n, b in want.items():
        assert have.get(n) == b, f"{n} differs"
    for n in extra:
        assert have.get(n) == USERS[n], f"the user's {n} changed"
    left = set(have) - set(want) - set(extra) - OURS
    assert not left, f"left behind: {left}"


def test_first_time(rig):
    card = Card(rig, "small", 8, "fat32")
    card.remember()
    with card.inside() as root:
        put(root, {"DCIM/100CANON/IMG_0001.CR3": USERS["DCIM/100CANON/IMG_0001.CR3"]})
    rig.insert(card)
    rig.start()
    c = rig.see(kind="plain", refuse="", refuseUnlock="", camera=True, empty=False, flags="unknown")
    j = rig.job("unlock", c)
    assert j["state"] == "ok" and j["ejected"], j
    assert rig.asked == 1
    rig.see_none()  # the card is still in the reader, but done with
    rig.remove()
    assert card.flags() == {"SCRIPT"}, card.flags()
    card.check_reference("--script")
    card.fsck()
    assert card.camera_start() == "canon"

    # first try in slot 1, and with another firmware
    assert not card.camera_script(slot=1)
    rig.insert(card)
    c = rig.see(bootflag="", script=True)
    rig.remove()
    assert card.camera_script(log=SCRIPT_LOG_BAD)
    rig.insert(card)
    rig.see(bootflag="mismatch")
    rig.remove()
    assert card.camera_script(log="fw sig")
    rig.insert(card)
    rig.see(bootflag="partial")
    rig.remove()
    assert card.camera_script()
    rig.insert(card)
    c = rig.see(bootflag="ok", script=True, kind="plain")

    # part 2 on the same card, without formatting it
    j = rig.job("install", c)
    assert j["state"] == "ok" and j["ejected"] and j["version"] == "0.6.3", j
    rig.remove()
    assert card.flags() == {"EOS_DEVELOP", "BOOTDISK"}
    with open(card.img, "rb") as f:  # the camera's loader looks for the short name
        f.seek(card.offset)
        assert b"AUTOEXECBIN" in f.read(64 << 20), "no short name AUTOEXEC.BIN"
    check_content(card, rig, "0.6.3", ["DCIM/100CANON/IMG_0001.CR3"])
    card.fsck()
    assert card.camera_start() == "ml"
    rig.stop()


def prepare(rig, name, fs="exfat", size=64):
    card = Card(rig, name, size, fs)
    card.remember()
    rig.insert(card)
    if not rig.proc:
        rig.start()
    before = rig.asked
    c = rig.see(kind="plain", refuse="")
    j = rig.job("install", c)
    assert j["state"] == "ok" and j["marked"] and rig.asked == before + 1, j
    rig.remove()
    card.check_reference("--eos-develop", "--bootdisk")
    return card


def test_another_card(rig):
    for name, fs, size in (("sdxc", "exfat", 64), ("big", "exfat", 256), ("sdhc", "fat32", 32)):
        card = prepare(rig, name, fs, size)
        check_content(card, rig, "0.6.3")
        card.fsck()
        assert card.camera_start() == "ml"
        # the next visit knows everything without asking
        rig.insert(card)
        c = rig.see(kind="ml", version="0.6.3", newest=True, flags="on")
        asked = rig.asked
        j = rig.job("install", c)  # "Install it again"
        assert j["state"] == "ok" and j["written"] == 0 and rig.asked == asked, j
        rig.remove()
    # too large to unlock the camera with
    rig.insert(card)
    rig.see(refuseUnlock="")
    rig.remove()
    big = Card(rig, "big2", 64, "exfat")
    rig.insert(big)
    c = rig.see(refuse="", refuseUnlock="too-big-for-unlock")
    j = rig.job("unlock", c)
    assert j["state"] == "error" and j["problem"]["code"] == "too-big-for-unlock", j
    rig.remove()
    rig.stop()


def by_hand(rig, name, version, fs="exfat", size=64, flags=True, ran=True, drop=()):
    """A card made with the written guide: no note of ours on it."""
    card = Card(rig, name, size, fs)
    with card.inside() as root:
        put(root, {n: b for n, b in rig.files(version).items() if n not in drop})
        users = {n: b for n, b in USERS.items() if ran or not n.startswith(("ML/SETTINGS", "ML/LOGS"))}
        put(root, users)
    if flags:
        card.mark()
    card.remember()
    card.users = list(users)
    return card


def test_update(rig):
    for fs, size in (("exfat", 64), ("fat32", 16)):
        card = by_hand(rig, "old-" + fs, "0.6.2", fs, size)
        rig.insert(card)
        if not rig.proc:
            rig.start()
        c = rig.see(kind="ml", version="0.6.2", newest=False)
        assert c["flags"] in ("on", "likely"), c
        asked = rig.asked
        steps = []
        j = rig.job("install", c, during=lambda j: steps.append(j["asking"]))
        assert j["state"] == "ok" and j["ejected"] and j["version"] == "0.6.3" and not j["marked"], j
        assert rig.asked == asked and not any(steps), "asked for rights"
        rig.remove()
        card.check_reference()
        check_content(card, rig, "0.6.3", card.users)
        card.fsck()
        assert card.camera_start() == "ml"
        rig.insert(card)
        rig.see(kind="ml", version="0.6.3", newest=True)
        rig.remove()

    # the files are there but the card was never marked, and never started the camera: now the rights are needed
    card = by_hand(rig, "unmarked", "0.6.2", flags=False, ran=False)
    rig.insert(card)
    c = rig.see(kind="unfinished", version="0.6.2", flags="unknown")
    asked = rig.asked
    j = rig.job("install", c)
    assert j["state"] == "ok" and rig.asked == asked + 1, j
    rig.remove()
    check_content(card, rig, "0.6.3", card.users)
    assert card.camera_start() == "ml"

    # "the menu doesn't open": everything is checked, and nothing written where it's right
    rig.insert(card)
    c = rig.see(kind="ml", newest=True)
    card_sectors = card.sectors()
    j = rig.job("install", c, force=True)
    assert j["state"] == "ok" and rig.asked == asked + 2 and j["written"] == 0, j
    rig.remove()
    assert card.sectors() == card_sectors
    rig.stop()


def test_unknown_version(rig):
    card = by_hand(rig, "unknown", "0.6.2")
    with card.inside() as root:
        b = bytearray(open(root + "/autoexec.bin", "rb").read())
        at = b.index(b"Commit: ") + 8
        old, new = bytes(b[at:at + 8]), b"01234567"
        b[at:at + 8] = new
        pad = b"".join(bytes([x ^ y]) for x, y in zip(old, new))  # keep the XOR of the file: change the same bytes elsewhere
        q = 4096 + at % 4
        for i, x in enumerate(pad):
            b[q + i] ^= x
        assert whole(bytes(b))
        open(root + "/autoexec.bin", "wb").write(b)
    rig.insert(card)
    rig.start()
    c = rig.see(kind="ml", version="", newest=False, built="2027-01-01")
    j = rig.job("install", c)
    assert j["state"] == "ok", j
    rig.remove()
    check_content(card, rig, "0.6.3", card.users)
    rig.stop()


def test_repair(rig):
    for what in ("missing", "cut", "empty"):
        card = by_hand(rig, "broken-" + what, "0.6.2", drop=("autoexec.bin",) if what == "missing" else ())
        if what != "missing":
            with card.inside() as root:
                with open(root + "/autoexec.bin", "r+b") as f:
                    f.truncate(100000 if what == "cut" else 0)
        assert card.camera_start() == "HANG"
        rig.insert(card)
        if not rig.proc:
            rig.start()
        c = rig.see(kind="broken")
        j = rig.job("install", c)
        assert j["state"] == "ok", j
        rig.remove()
        assert card.camera_start() == "ml"
        check_content(card, rig, "0.6.3", card.users)
    rig.stop()


def test_interrupted(rig):
    """Stopped at several points; the card always starts the camera, and the next run finishes."""
    for n, point in enumerate(("start", "write ML/", "write autoexec.bin", "move ML/", "remove ML/modules/R6_190.sym", "move ML/modules/", "move autoexec.bin", "move ML/modules/R6_190.sym", "finish")):
        card = by_hand(rig, f"cut{n}", "0.6.2", "exfat" if n % 2 else "fat32", 64 if n % 2 else 8)
        rig.insert(card)
        if not rig.proc:
            rig.start()
        c = rig.see(kind="ml", version="0.6.2")
        open(rig.fault, "w").write(point)
        os.chown(rig.fault, rig.uid, rig.uid)
        j = rig.job("install", c)
        assert j["state"] == "error" and not j["danger"], j
        assert not os.path.exists(rig.fault), f"never got to {point}"
        rig.remove()
        assert card.camera_start() == "ml", point
        one_version(card, rig)
        rig.insert(card)
        c = rig.see(kind="ml" if point == "start" else "unfinished")
        j = rig.job("install", c)
        assert j["state"] == "ok", j
        rig.remove()
        check_content(card, rig, "0.6.3", card.users)
        card.fsck()
    rig.stop()


def test_pulled(rig):
    """What is really on the card at every step, if it's pulled right then: a copy of the image without what the
    system still holds in memory. autoexec.bin must be a whole one in each of them."""
    for fs in ("fat32", "exfat"):
        card = by_hand(rig, "pull-" + fs, "0.6.2", fs, 0.6)
        rig.insert(card)
        if not rig.proc:
            rig.start()
        c = rig.see(kind="ml", version="0.6.2")
        open(rig.fault, "w").write("each")
        shots = []

        def look(j):
            p = rig.fault + ".paused"
            if os.path.exists(p):
                step = open(p).read()
                # all moves, and one write out of eight
                if not step.startswith("write") or len(shots) % 8 == 0 or "autoexec" in step:
                    shots.append((step, f"{rig.dir}/shot{len(shots)}.img"))
                    sh("cp", "--sparse=always", card.img, shots[-1][1])
                os.remove(p)
        j = rig.job("install", c, during=look)
        assert j["state"] == "ok", j
        os.remove(rig.fault)
        rig.remove()
        seen = set()
        for step, img in shots:
            shot = Card(rig, "x", 0, fs, source=img)
            r = shot.camera_start()
            assert r == "ml", f"{fs}: pulled at '{step}': {r}"
            try:
                one_version(shot, rig)
            except OSError as e:
                raise AssertionError(f"{fs}: pulled at '{step}': symbols are there and {e}") from e
            with shot.inside() as root:
                b = open(root + "/autoexec.bin", "rb").read()
                seen.add(sha(b) == sha(rig.files("0.6.3")["autoexec.bin"]))
                assert open(root + "/DCIM/100CANON/IMG_0001.CR3", "rb").read() == USERS["DCIM/100CANON/IMG_0001.CR3"]
            os.remove(img)
        print(f"   {fs}: {len(shots)} moments looked at")
        assert len(shots) > 20 and seen == {True, False}, "both the old and the new autoexec.bin must appear"
    rig.stop()


def test_permission(rig):
    card = Card(rig, "perm", 64, "exfat")
    card.remember()
    rig.insert(card)
    rig.start()
    c = rig.see(kind="plain")
    rig.permission = "no"
    j = rig.job("install", c)
    assert j["state"] == "error" and j["problem"]["code"] == "declined", j
    card.check_reference()
    c = rig.see(kind="unfinished", flags="unknown")  # all the files, not marked: harmless, but not done
    rig.permission = "nobody"  # no window to ask: the command line way
    ran = []

    def type_it(j):
        if j["command"] and not ran:
            import shlex
            cmd = shlex.split(j["command"])
            assert cmd[0] == "sudo" and cmd[1] == rig.binary, cmd
            ran.append(1)
            rig.helper(cmd[1:])
    j = rig.job("install", c, during=type_it)
    assert j["state"] == "ok" and ran, j
    rig.permission = "yes"
    rig.remove()
    card.check_reference("--eos-develop", "--bootdisk")
    assert card.camera_start() == "ml"
    rig.stop()


def test_lost_files(rig):
    """Files copied just before the first sectors are written can get lost (seen on Windows): copied again."""
    card = Card(rig, "lose", 64, "exfat")
    rig.insert(card)
    rig.start()
    rig.permission = "lose"
    j = rig.job("install", rig.see(kind="plain"))
    assert j["state"] == "ok" and "2 files were lost" in rig.get("log"), j
    rig.remove()
    check_content(card, rig, "0.6.3")
    assert card.camera_start() == "ml"
    rig.stop()


def test_taken_out(rig):
    """The card disappears in the middle of the copy."""
    card = by_hand(rig, "gone", "0.6.2")
    rig.insert(card)
    rig.start()
    c = rig.see(kind="ml")
    open(rig.fault, "w").write("each")
    pulled = []

    def pull(j):
        p = rig.fault + ".paused"
        if os.path.exists(p):
            if open(p).read().startswith("move") and not pulled:
                pulled.append(1)
                card.pull()
                os.remove(rig.fault)
            os.remove(p)
    j = rig.job("install", c, during=pull)
    assert pulled and j["problem"]["code"] == "card-gone", j
    rig.card = None
    assert card.camera_start() == "ml"
    rig.insert(card)
    j = rig.job("install", rig.see(kind="unfinished"))
    assert j["state"] == "ok", j
    rig.remove()
    check_content(card, rig, "0.6.3", card.users)
    rig.stop()


def test_refused(rig):
    # an exFAT card whose checksum is already wrong
    card = Card(rig, "sum", 64, "exfat")
    with open(card.img, "r+b") as f:
        f.seek(card.offset + 23 * 512)
        f.write(b"\x01\x02\x03\x04")
    bad = card.sectors()
    rig.insert(card)
    rig.start()
    j = rig.job("install", rig.see(kind="plain"))
    assert j["state"] == "error" and j["problem"]["code"] == "bad-boot-sector", j
    rig.remove()
    assert card.sectors() == bad

    # write protected
    card = Card(rig, "lock", 8, "fat32")
    card.attach(mount=False, readonly=True)
    rig.card = card
    c = rig.see(refuse="locked")
    j = rig.job("install", c)
    assert j["problem"]["code"] == "locked", j
    rig.remove()

    # full
    card = Card(rig, "full", 0.3, "fat32")
    with card.inside() as root:
        free = os.statvfs(root).f_bavail * os.statvfs(root).f_bsize
        open(root + "/DCIM/100CANON/MVI_0001.MP4", "wb").write(b"\1" * (free - 2000000))
    rig.insert(card)
    j = rig.job("install", rig.see(kind="plain"))
    assert j["problem"]["code"] == "no-space" and j["problem"]["need"] > j["problem"]["free"] > 0, j
    rig.remove()
    with card.inside() as root:
        assert not os.path.exists(root + "/autoexec.bin")

    # Magic Lantern for another camera
    card = by_hand(rig, "other", "0.6.2")
    with card.inside() as root:
        b = open(root + "/autoexec.bin", "rb").read().replace(b"Camera   : R6\n", b"Camera   : R \n")
        open(root + "/autoexec.bin", "wb").write(b)
    rig.insert(card)
    j = rig.job("install", rig.see(kind="other"))
    assert j["problem"]["code"] == "other-camera", j
    rig.remove()
    with card.inside() as root:
        assert open(root + "/autoexec.bin", "rb").read() == b

    # in use by another program, for longer than we wait
    card = Card(rig, "busy", 64, "exfat")
    rig.insert(card)
    c = rig.see(kind="plain")
    hold = open(rig.media + "/EOS_DIGITAL/hold.txt", "w")
    j = rig.job("install", c)
    assert j["problem"]["code"] == "busy", j
    hold.close()
    assert not card.flags()
    rig.remove()

    # another card in the same place, chosen from an old page
    other = Card(rig, "swap", 64, "exfat")
    rig.insert(other)
    j = rig.job("install", c)
    assert j["problem"]["code"] == "card-gone", j
    rig.remove()
    rig.stop()


def test_offline(rig):
    card = Card(rig, "off", 64, "exfat")
    rig.github_up = False
    rig.insert(card)
    rig.start()
    c = rig.see(kind="plain")
    assert rig.get("cards")["releases"]["R6.190"]["state"] == "offline"
    j = rig.job("install", c)
    assert j["problem"]["code"] == "offline", j
    assert rig.post("zip", b"not a zip") == {"error": "zip-damaged"}
    assert rig.post("zip", open(rig.zip("0.6.2"), "rb").read()) == {"version": "0.6.2"}
    j = rig.job("install", c)
    assert j["state"] == "ok" and j["version"] == "0.6.2", j
    rig.remove()
    check_content(card, rig, "0.6.2")
    rig.github_up = True
    rig.stop()


def test_log(rig):
    card = by_hand(rig, "log", "0.6.2")
    rig.insert(card)
    rig.start()
    c = rig.see(kind="ml")
    rig.permission = "no"
    rig.job("install", c, force=True)
    rig.permission = "yes"
    log = rig.get("log")
    for word in (pwd.getpwuid(rig.uid).pw_name, socket.gethostname(), rig.home, "EOS_DIGITAL"):
        assert word not in log, f"{word} in the log"
    print("   " + log.replace("\n", "\n   ").rstrip())
    rig.remove()
    rig.stop()


def test_release_build(rig):
    """The program people get must not touch a loop device, not even as root with the right command line."""
    release = os.path.join(os.path.dirname(rig.binary), "release")
    card = by_hand(rig, "rel", "0.6.3", flags=False)
    rig.insert(card)
    before = card.sectors()
    size = int(open(f"/sys/class/block/{os.path.basename(card.part)}/size").read()) * 512
    serial = sh("blkid", "-p", "-s", "UUID", "-o", "value", card.part).stdout.strip()
    auto = sha(rig.files("0.6.3")["autoexec.bin"])
    out = rig.dir + "/out"
    os.makedirs(out, mode=0o700)
    os.chown(out, rig.uid, rig.uid)

    def run(binary, name, **change):
        a = {"device": card.part, "fs": "exFAT", "serial": serial, "size": size, "offset": card.offset, "set": "BOOTDISK,EOS_DEVELOP",
             "autoexec": auto, "dir": out, "name": name, "owner": rig.uid, **change}
        cmd = [binary, "--card-helper"] + [x for k, v in a.items() for x in ("-" + k, str(v))]
        r = subprocess.run(cmd, env={"MLI_TEST_DISK": ",".join(rig.readers), "PATH": "/usr/bin:/bin"}, capture_output=True, text=True)
        p = f"{out}/{name}.json"
        import json
        return r.returncode, json.load(open(p))["Code"] if os.path.exists(p) else None
    assert run(release, "released") == (1, "card-gone")
    # the disks of this system: the one with the root folder, whatever it's called
    root = sh("findmnt", "-n", "-o", "SOURCE", "/").stdout.strip()
    for n, b in enumerate((release, rig.binary)):
        assert run(b, f"rootdisk{n}", device=root)[1] == "card-gone", root
    # and the helper of the test build, asked wrong things
    assert run(rig.binary, "serial", serial="0000-0001") == (1, "card-changed")
    assert run(rig.binary, "sizes", size=size - 512) == (1, "card-changed")
    assert run(rig.binary, "hash", autoexec="0" * 64) == (1, "no-autoexec")
    assert run(rig.binary, "script", set="SCRIPT") == (1, "refused")
    # root must not write into a folder that isn't the user's, nor through a link
    os.makedirs(rig.dir + "/rootdir", mode=0o700)
    assert run(rig.binary, "nodir", dir=rig.dir + "/rootdir") == (3, None) and not os.listdir(rig.dir + "/rootdir")
    os.symlink(rig.dir + "/rootdir/x", out + "/link.json")
    assert run(rig.binary, "link")[0] == 3 and not os.listdir(rig.dir + "/rootdir")
    assert card.part in open("/proc/mounts").read(), "the card was touched"
    now = card.sectors()
    assert now == before, f"written by a refused request: {[(i, before[i], now[i]) for i in range(len(now)) if now[i] != before[i]][:20]}"
    assert run(rig.binary, "good") == (0, "ok")
    assert os.stat(out + "/good.bin").st_uid == rig.uid and open(out + "/good.bin", "rb").read() == before
    rig.remove()
    assert card.camera_start() == "ml"


def snapshot(card):
    with card.inside() as root:
        return read_all(root), card.sectors()


def one_version(card, rig):
    """If there is a symbol file, then autoexec.bin and every module are of its version."""
    with card.inside() as root:
        if not os.path.exists(root + "/ML/modules/R6_190.sym"):
            return  # no module is loaded: one that was being written may even be unreadable
        have = {"ML/modules/" + n: b for n, b in read_all(root + "/ML/modules").items()}
        have["autoexec.bin"] = open(root + "/autoexec.bin", "rb").read()
    sym = have["ML/modules/R6_190.sym"]
    for v in ("0.6.2", "0.6.3"):
        files = rig.files(v)
        if sym == files["ML/modules/R6_190.sym"]:
            bad = [n for n, b in files.items() if (n.startswith("ML/modules/") or n == "autoexec.bin") and have.get(n) != b]
            assert not bad, f"symbols of {v}, but not {bad}"
            return
    raise AssertionError("unknown symbols")


def test_swapped(rig):
    """Another card takes the place of the chosen one, with the same name: nothing may be written on it."""
    other = Card(rig, "other", 64, "exfat")
    with other.inside() as root:
        put(root, {"DCIM/100CANON/IMG_9999.CR3": b"not yours"})
    want = snapshot(other)

    # while the new version is downloaded
    rig.github_open.clear()
    card = by_hand(rig, "mine", "0.6.2")
    rig.insert(card)
    rig.start()
    c, swapped = rig.see(kind="ml", version="0.6.2"), []

    def swap(j):
        if not swapped:
            time.sleep(0.5)
            card.pull()
            rig.card = None
            rig.insert(other)
            swapped.append(1)
            rig.github_open.set()
    j = rig.job("install", c, during=swap)
    assert j["state"] == "error" and j["problem"]["code"] == "card-changed" and not j["danger"], j
    rig.remove()
    assert snapshot(other) == want, "the other card was written on"
    assert card.camera_start() == "ml"

    # in the middle of the copy
    for when in ("write ML/", "remove ML/modules/R6_190.sym", "move ML/", "move autoexec.bin", "finish"):
        rig.insert(card)
        c = rig.see(version="0.6.2")
        open(rig.fault, "w").write("each")
        swapped.clear()

        def swap2(j):
            p = rig.fault + ".paused"
            if os.path.exists(p):
                if open(p).read().startswith(when) and not swapped:
                    os.remove(rig.fault)
                    card.pull()
                    rig.card = None
                    rig.insert(other)
                    swapped.append(1)
                os.remove(p)
        j = rig.job("install", c, during=swap2)
        assert swapped and j["state"] == "error" and j["problem"]["code"] == "card-changed", (when, j)
        rig.remove()
        assert snapshot(other) == want, f"the other card was written on at {when}"
        assert card.camera_start() == "ml", when
        one_version(card, rig)
        card = by_hand(rig, "mine" + str(len(when)), "0.6.2")

    # the same card, out and in again during the download: it has to be chosen again, and then it goes on
    rig.stop()
    rig.github_open.clear()
    rig.insert(card)
    rig.start()
    c = rig.see(version="0.6.2")
    swapped.clear()

    def again(j):
        if not swapped:
            time.sleep(0.5)
            card.pull()
            rig.card = None
            time.sleep(0.5)
            rig.insert(card)
            swapped.append(1)
            rig.github_open.set()
    j = rig.job("install", c, during=again)
    assert j["problem"]["code"] in ("card-gone", "card-changed"), j
    j = rig.job("install", rig.see(version="0.6.2"))
    assert j["state"] == "ok", j
    rig.remove()
    check_content(card, rig, "0.6.3", card.users)
    rig.stop()


def test_limit(rig):
    """GitHub has had enough questions from this address: say so, and don't go on asking."""
    rig.github_code = 403
    card = Card(rig, "limit", 64, "exfat")
    rig.insert(card)
    rig.start()
    c = rig.see(kind="plain")
    assert rig.get("cards")["releases"]["R6.190"]["state"] == "limit"
    end = time.time() + 12
    while time.time() < end:
        rig.get("cards")
        time.sleep(0.5)
    assert rig.questions == 1, rig.questions
    assert rig.job("install", c)["problem"]["code"] == "limit"
    rig.github_code = 200
    j = rig.job("install", c)
    assert j["state"] == "ok", j
    rig.remove()
    rig.stop()


def test_as_root(rig):
    """Started with sudo."""
    card = Card(rig, "sudo", 64, "exfat")
    rig.insert(card)
    rig.start(root=True)
    j = rig.job("install", rig.see(kind="plain"))
    assert j["state"] == "ok" and rig.asked == 0, j
    rig.remove()
    check_content(card, rig, "0.6.3")
    assert card.camera_start() == "ml"
    rig.stop()


def test_cancel(rig):
    """The line to type: the user gives up, or takes the card out."""
    card = Card(rig, "line", 8, "fat32")
    rig.insert(card)
    rig.start()
    rig.permission = "nobody"
    said = []

    def stop(j):
        if j["command"] and not said:
            said.append(time.time())
            assert rig.post("cancel", {}) is True
    j = rig.job("unlock", rig.see(kind="plain"), during=stop)
    assert j["problem"]["code"] == "declined" and time.time() - said[0] < 3, j
    assert rig.post("cancel", {}) is False
    said.clear()

    def out(j):
        if j["command"] and not said:
            said.append(1)
            rig.remove()
    j = rig.job("unlock", rig.see(script=False, kind="plain"), during=out)
    assert j["problem"]["code"] == "card-gone", j
    assert not card.flags()

    # the card of another camera isn't for this: it would no longer start that one
    other = by_hand(rig, "other", "0.6.2")
    with other.inside() as root:
        b = open(root + "/autoexec.bin", "rb").read().replace(b"Camera   : R6\n", b"Camera   : R \n")
        open(root + "/autoexec.bin", "wb").write(b)
    small = Card(rig, "small", 8, "fat32")
    with small.inside() as root:
        put(root, {"autoexec.bin": b})
    small.mark()
    before = small.sectors()
    rig.insert(small)
    j = rig.job("unlock", rig.see(kind="other"))
    assert j["problem"]["code"] == "other-camera", j
    rig.remove()
    assert small.sectors() == before
    rig.stop()


def test_ejected_by_hand(rig):
    """The user ejects the card in the file manager: it isn't opened again behind their back."""
    card = by_hand(rig, "mine", "0.6.3")
    rig.insert(card)
    rig.start()
    rig.see(kind="ml", newest=True)
    card.unmount()
    rig.see_none()
    time.sleep(3)
    assert not rig.get("cards")["cards"] and card.part not in open("/proc/mounts").read()
    card.mount()  # opened again in the file manager
    rig.see(kind="ml")
    rig.remove()
    rig.see_none()
    rig.insert(card)
    rig.see(kind="ml")
    rig.remove()
    rig.stop()


def test_twice(rig):
    """Opened twice: the second one shows the page of the first."""
    rig.start()
    second = rig.run()
    url = second.stdout.readline().strip()
    assert second.wait(5) == 0 and "/open/" in url, url
    with urllib.request.urlopen(url) as r:
        assert r.url == rig.url, r.url
    rig.stop()


def test_names(rig):
    """What the camera gives no name, and names that aren't plain."""
    for label, want in (("Foto pi\u00f9 belle"[:11], "Foto pi\u00f9 be"), ("A' \"B$ C", "A' \"B$ C")):
        card = Card(rig, "n", 64, "exfat", label=label)
        with card.inside() as root:
            put(root, {f"DCIM/100CANON/IMG_{i:04}.CR3": b"x" for i in range(7)})
        rig.insert(card)
        if not rig.proc:
            rig.start()
        c = rig.see(label=want, photos=7)
        j = rig.job("install", c)
        assert j["state"] == "ok", j
        rig.remove()
    rig.stop()


def test_cameras(rig):
    """A second camera with two firmwares, and nothing to unlock: each gets its own files, and never another's card."""
    zip100, files100 = made_up_release("X1", "100", "e096932f9", 5)
    zip110, files110 = made_up_release("X1", "110", "e096932f9", 6)
    rig.extra = {"magiclantern-test-X1-1.0.0-v0.1.zip": zip100, "magiclantern-test-X1-1.1.0-v0.2.zip": zip110}
    rig.cameras = "1"
    card = Card(rig, "x1", 64, "exfat")
    rig.insert(card)
    rig.start()
    assert [c["id"] for c in rig.get("info")["cameras"]] == ["R6.190", "X1.100", "X1.110"]
    c = rig.see(kind="plain", port="")
    for bad in (("unlock", "X1.100"), ("install", ""), ("install", "R5.1")):  # nothing to unlock, not said, not known
        try:
            rig.job(bad[0], c, port=bad[1])
            raise AssertionError(f"accepted {bad}")
        except urllib.error.HTTPError as e:
            assert e.code == 409
    j = rig.job("install", c, port="X1.100")
    assert j["state"] == "ok" and j["version"] == "0.1", j
    rig.remove()

    def content(files):
        with card.inside() as root:
            have = read_all(root)
        assert {n: b for n, b in have.items() if n != "ML/installer.json"} == files, set(have) ^ set(files)
    content(files100)
    assert card.flags() == {"EOS_DEVELOP", "BOOTDISK"}
    rig.insert(card)
    c = rig.see(kind="ml", port="X1.100", newest=True, version="0.1")
    assert set(rig.get("cards")["releases"]) == {"X1.100"}  # GitHub isn't asked about cameras nobody has
    j = rig.job("install", c, port="R6.190")
    assert j["problem"]["code"] == "other-camera", j
    rig.see(kind="ml", port="X1.100")
    j = rig.job("install", c, port="X1.110")  # the camera's firmware was updated
    assert j["state"] == "ok" and j["version"] == "0.2", j
    rig.remove()
    content(files110)
    rig.stop()


def program_job(rig, until=None):
    """Update the program, until the job ends with an error, or until() says so."""
    rig.post("program", {})
    end = time.time() + 40
    while time.time() < end:
        try:
            j = rig.get("job")
        except OSError:  # nobody answers between the old one and the new one
            j = {"state": "run"}
        if j["state"] != "run" or until and until(j):
            return j
        time.sleep(0.02)
    raise AssertionError(f"job never ends: {j}")


def offered(rig):
    """What the page would show, when GitHub has answered."""
    for _ in range(100):
        r = rig.get("cards")
        if r["releases"]["R6.190"]["state"] != "loading":
            break
        time.sleep(0.05)
    time.sleep(0.3)  # there may be one more question, for the release before
    return rig.get("cards")["program"]


def nothing_left(rig, folder):
    """Only the program in its folder, and nothing of the update in the private one."""
    end = time.time() + 5
    while True:
        here, mine = os.listdir(folder), [n for n in os.listdir(rig.home + "/.config/ML-R6-card-installer") if not n.startswith("card-")]
        if here == ["Magic-Lantern-Installer"] and set(mine) <= {"page.txt"}:
            return
        assert time.time() < end, (here, mine)
        time.sleep(0.1)


def test_program_update(rig):
    """The program replaces itself, starts again at the same address, and works."""
    folder = rig.own_copy()
    rig.offer()
    card = Card(rig, "after", 64, "exfat")
    rig.insert(card)
    rig.start()
    url, old = rig.url, rig.proc.pid
    assert offered(rig) == "0.10.0" and rig.version() == "0.9.0"
    rig.post("program", {})
    rig.taken_over()
    assert rig.url == url and rig.proc.pid != old
    assert sha(open(rig.binary, "rb").read()) == sha(open(rig.original + "-0.10.0", "rb").read())
    s = os.stat(rig.binary)
    assert s.st_mode & 0o7777 == 0o755 and s.st_uid == rig.uid, s
    nothing_left(rig, folder)
    assert offered(rig) == "" and rig.get("job") is None
    try:
        rig.post("program", {})
        raise AssertionError("updated again")
    except urllib.error.HTTPError as e:
        assert e.code == 409
    # opened once more, it leads to the same page; and it still prepares a card, with its own helper
    again = subprocess.run([rig.binary, "--no-browser"], env={"HOME": rig.home, "XDG_CONFIG_HOME": rig.home + "/.config"}, user=rig.uid, capture_output=True, text=True, timeout=10)
    assert again.stdout.startswith(url.rsplit("/", 2)[0] + "/open/"), again
    j = rig.job("install", rig.see(kind="plain"))
    assert j["state"] == "ok" and rig.asked == 1, j
    rig.remove()
    check_content(card, rig, "0.6.3")
    rig.stop()


def test_program_root(rig):
    """Started with sudo: the new file is still the user's."""
    folder = rig.own_copy()
    rig.offer()
    rig.start(root=True)
    assert offered(rig) == "0.10.0"
    rig.post("program", {})
    rig.taken_over()
    nothing_left(rig, folder)
    assert os.stat(rig.binary).st_uid == rig.uid
    rig.stop()


def test_program_not_offered(rig):
    """Nothing newer, nothing for this system, or no answer: not a word, and the rest works."""
    def check(what, want="", state="ok", **set_):
        for k, v in set_.items():
            setattr(rig, k, v)
        rig.start()
        got = offered(rig), rig.get("cards")["releases"]["R6.190"]["state"]
        assert got == (want, state), f"{what}: {got}"
        if not want:
            try:
                rig.post("program", {})
                raise AssertionError(f"{what}: updated")
            except urllib.error.HTTPError as e:
                assert e.code == 409
        rig.stop()
        rig.github_up, rig.github_code, rig.before = True, 200, None

    rig.own_copy()
    rig.offer()
    everything = rig.program
    check("newer", "0.10.0")
    check("the files of the same version in a newer release", before=everything)
    check("another file in the release before", "0.10.0", before={**everything, ASSET: b"x"})
    check("no network", state="offline", github_up=False)
    check("GitHub has had enough questions", state="limit", github_code=403)
    check("no file for this system", program={"Magic-Lantern-Installer-Mac.zip": b"x", "SHA256SUMS.txt": b"x"})
    check("no list of checksums", program={ASSET: everything[ASSET]})
    check("a release without the program", program={})
    check("an old release", program=everything, tag="v0.8.0")
    check("the same version", tag="v0.9.0")
    check("a tag without a version", tag="nightly")
    rig.tag = "v0.9.0"
    rig.own_copy("0.10.0")
    check("the release before is the newest again")
    rig.binary = rig.original
    check("a build to try", tag="v0.10.0")


def test_program_bad(rig):
    """Whatever goes wrong, the program that was there stays, and works."""
    folder = rig.own_copy()
    mine = sha(open(rig.binary, "rb").read())
    rig.offer()
    good = dict(rig.program)
    rig.start()
    url = rig.url
    assert offered(rig) == "0.10.0"

    def check(what, code):
        j = program_job(rig)
        assert j["state"] == "error" and j["problem"]["code"] == code, (what, j)
        assert rig.url == url and rig.version() == "0.9.0" and rig.proc.poll() is None, what
        assert sha(open(rig.binary, "rb").read()) == mine, what
        os.chmod(folder, 0o755)
        nothing_left(rig, folder)
        assert offered(rig) == "0.10.0", what  # to try again

    tgz = good[ASSET]
    rig.program = {**good, "SHA256SUMS.txt": good["SHA256SUMS.txt"].replace(b"a", b"b")}
    check("another checksum in the list", "update-download")
    rig.program = {**good, ASSET: tgz[:5000] + b"xxxx" + tgz[5004:]}
    check("another file", "update-download")
    rig.program = good
    rig.cut = len(tgz) // 2
    check("the download stops", "update-download")
    rig.cut = 0
    rig.github_up = False
    check("no network any more", "update-download")
    rig.github_up = True
    os.chmod(folder, 0o555)
    check("a folder that can't be written", "update-place")
    for step in ("takeover start", "takeover listen"):
        open(rig.fault, "w").write(step)
        os.chown(rig.fault, rig.uid, rig.uid)
        check(step, "update-place")
        assert not os.path.exists(rig.fault), f"never got to {step}"
    os.rename(rig.binary, rig.binary + "2")
    j = program_job(rig)
    assert j["problem"]["code"] == "update-place", j
    os.rename(rig.binary + "2", rig.binary)

    # a file that isn't the program, with the right checksums
    rig.stop()
    bad = b"not a tar"
    rig.program = {ASSET: bad, "SHA256SUMS.txt": f"{sha(bad)}  {ASSET}\n".encode()}
    rig.start()
    url = rig.url
    assert offered(rig) == "0.10.0"
    check("not a program", "update-place")

    # the release says 0.10.0, the file in it is still the old version: nothing to do, and no more offers
    rig.stop()
    rig.offer("0.9.0", tag="v0.10.0")
    rig.start()
    assert offered(rig) == "0.10.0"
    j = program_job(rig)
    assert j["state"] == "ok" and j["problem"] is None and offered(rig) == "" and rig.version() == "0.9.0", j
    nothing_left(rig, folder)

    # and in the end the good one
    rig.stop()
    rig.offer()
    rig.start()
    assert offered(rig) == "0.10.0"
    rig.post("program", {})
    rig.taken_over()
    nothing_left(rig, folder)
    rig.stop()


def test_program_busy(rig):
    """Never together with a card, and a program killed in the middle leaves nothing behind."""
    folder = rig.own_copy()
    mine = sha(open(rig.binary, "rb").read())
    rig.offer()
    card = Card(rig, "busy", 64, "exfat")
    rig.insert(card)
    rig.start()
    assert offered(rig) == "0.10.0"

    def refused(path, body):
        try:
            rig.post(path, body)
            raise AssertionError(f"{path} accepted")
        except urllib.error.HTTPError as e:
            assert e.code == 409
    c = rig.see(kind="plain")
    tried = []

    def during(j):
        if not tried:
            tried.append(1)
            refused("program", {})
            rig.github_open.set()
    rig.github_open.clear()
    j = rig.job("install", c, during=during)
    assert j["state"] == "ok" and tried and rig.version() == "0.9.0", j
    rig.remove()
    check_content(card, rig, "0.6.3")

    rig.github_open.clear()
    program_job(rig, until=lambda j: j.get("steps") and j["steps"][0]["state"] == "run")
    refused("job", {"type": "install", "card": c["id"], "port": "R6.190"})
    refused("program", {})
    refused("quit", {})
    assert len(os.listdir(folder)) == 2
    rig.proc.kill()
    rig.proc.wait()
    rig.proc = None
    rig.github_open.set()
    assert sha(open(rig.binary, "rb").read()) == mine
    rig.start()
    nothing_left(rig, folder)

    # the old one is killed when the new one is already there: the page goes on all the same
    assert offered(rig) == "0.10.0"
    open(rig.fault, "w").write("each")
    os.chown(rig.fault, rig.uid, rig.uid)
    program_job(rig, until=lambda j: os.path.exists(rig.fault + ".paused"))
    rig.proc.kill()
    rig.proc.wait()
    os.remove(rig.fault)
    os.remove(rig.fault + ".paused")
    end = time.time() + 10
    while rig.version() != "0.10.0":
        assert time.time() < end, "nobody at the address"
        time.sleep(0.05)
    rig.proc = Running(rig.binary)
    rig.stop()
    rig.start()
    nothing_left(rig, folder)
    rig.stop()


def main():
    binary, zips, reference, uid = main_args()
    only = sys.argv[5:]
    if only == ["--list"]:
        print(*(n[5:] for n in globals() if n.startswith("test_")))
        return
    tests = [(n, f) for n, f in globals().items() if n.startswith("test_") and (not only or n[5:] in only)]
    for name, f in tests:
        start = time.time()
        rig = Rig(binary, zips, reference, uid)
        print(name, flush=True)
        try:
            f(rig)
            print(f"   ok, {time.time() - start:.1f} s", flush=True)
        except BaseException:
            if rig.proc:
                print(rig.get("log"))
            raise
        finally:
            rig.close()
    print("ALL OK", len(tests))


main()
