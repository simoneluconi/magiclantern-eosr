package helper

import (
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"syscall"
	"testing"

	"mlinstaller/internal/bootsector"
	"mlinstaller/internal/disk"
	"mlinstaller/internal/mltest"
)

// fakeRaw is a card in memory, with faults.
type fakeRaw struct {
	data     []byte
	writes   int
	failAt   int // fail the n-th write (1 = first)
	failErr  error
	forget   bool // accept writes and keep nothing
	failBack bool // after the failure nothing works any more
	closed   bool
}

func (r *fakeRaw) ReadAt(p []byte, off int64) (int, error) { return copy(p, r.data[off:]), nil }
func (r *fakeRaw) WriteAt(p []byte, off int64) (int, error) {
	r.writes++
	if r.failAt > 0 && (r.writes == r.failAt || r.writes > r.failAt && r.failBack) {
		return 0, r.failErr
	}
	if r.forget {
		return len(p), nil
	}
	return copy(r.data[off:], p), nil
}
func (r *fakeRaw) Flush() error { return nil }
func (r *fakeRaw) Close() error { r.closed = true; return nil }

type rig struct {
	card disk.Card
	raw  *fakeRaw
	auto []byte
	req  Request
	open int
}

func newRig(t *testing.T, fs string) *rig {
	auto := mltest.Autoexec("5367574b6", 1)
	sum := sha256.Sum256(auto)
	g := &rig{auto: auto, raw: &fakeRaw{data: mltest.BootArea(fs, 0x1234ABCD, 8<<30)}}
	g.card = disk.Card{Device: "/dev/sdx1", Disk: "/dev/sdx", FS: fs, Serial: "1234-ABCD", Size: 8 << 30, DiskSize: 8<<30 + 4<<20,
		Offset: 4 << 20, Mount: "/media/x", Removable: true}
	g.req = Request{Device: "/dev/sdx1", FS: fs, Serial: "1234-ABCD", Size: 8 << 30, Offset: 4 << 20,
		Set: []bootsector.Flag{bootsector.Bootdisk, bootsector.EOSDevelop}, Autoexec: hex.EncodeToString(sum[:]),
		Dir: t.TempDir(), Name: "card-test"}
	return g
}

func (g *rig) run() Result {
	return run(g.req, env{
		find: func(d string) (disk.Card, error) {
			if d != g.card.Device {
				return disk.Card{}, disk.ErrNotFound
			}
			return g.card, nil
		},
		open: func(disk.Card) (disk.Raw, error) { g.open++; return g.raw, nil },
		auto: func(disk.Card) ([]byte, error) {
			if g.auto == nil {
				return nil, os.ErrNotExist
			}
			return g.auto, nil
		},
	})
}

func TestWrites(t *testing.T) {
	for _, fs := range []string{"FAT32", "exFAT"} {
		g := newRig(t, fs)
		before := bytes.Clone(g.raw.data)
		r := g.run()
		if r.Code != OK || !g.raw.closed {
			t.Fatalf("%s: %+v", fs, r)
		}
		in, err := bootsector.Parse(g.raw.data)
		if err != nil || !in.Flags[bootsector.Bootdisk] || !in.Flags[bootsector.EOSDevelop] {
			t.Errorf("%s: %v %v", fs, in, err)
		}
		if b, err := os.ReadFile(filepath.Join(g.req.Dir, "card-test.bin")); err != nil || !bytes.Equal(b, before) {
			t.Errorf("%s: backup: %v", fs, err)
		}
		// once more: nothing to write, no second backup
		n := g.raw.writes
		if r := g.run(); r.Code != Unchanged || g.raw.writes != n {
			t.Errorf("%s: again: %+v", fs, r)
		}
	}
}

// A Mac opens the card by its name after the password: another card with the same name by then.
func TestSwappedWhileAsking(t *testing.T) {
	g := newRig(t, "exFAT")
	uuid := "11111111-2222-3333-4444-555555555555"
	g.card.Serial, g.req.Serial = uuid, uuid
	if r := g.run(); r.Code != OK {
		t.Fatalf("the same card: %+v", r)
	}
	g = newRig(t, "exFAT")
	g.card.Serial, g.req.Serial = uuid, uuid
	before := bytes.Clone(g.raw.data)
	r := run(g.req, env{
		find: func(string) (disk.Card, error) { return g.card, nil },
		open: func(disk.Card) (disk.Raw, error) {
			g.card.Serial = "99999999-2222-3333-4444-555555555555"
			return g.raw, nil
		},
		auto: func(disk.Card) ([]byte, error) { return g.auto, nil },
	})
	if r.Code != Changed || g.raw.writes != 0 || !bytes.Equal(before, g.raw.data) || !g.raw.closed {
		t.Errorf("another card: %+v, %d writes", r, g.raw.writes)
	}
}

func TestRefusals(t *testing.T) {
	for _, c := range []struct {
		name   string
		change func(g *rig)
		code   string
		detail string
	}{
		{"system disk", func(g *rig) { g.card.System = true }, Refused, disk.SystemDisk},
		{"fixed disk", func(g *rig) { g.card.Removable = false }, Refused, disk.NotRemovable},
		{"NTFS", func(g *rig) { g.card.FS = "NTFS" }, Refused, disk.BadFS},
		{"FAT16", func(g *rig) { g.card.FS = "FAT16" }, Refused, disk.BadFS},
		{"tiny", func(g *rig) { g.card.Size, g.card.DiskSize = 50<<20, 50<<20 }, Refused, disk.BadSize},
		{"huge", func(g *rig) { g.card.DiskSize = 4000 << 30 }, Refused, disk.BadSize},
		{"volume larger than its disk", func(g *rig) { g.card.Size = g.card.DiskSize + 1 }, Refused, disk.BadSize},
		{"no partition table", func(g *rig) { g.card.Offset = 0 }, Refused, disk.NoPartition},
		{"small partition on a large disk", func(g *rig) { g.card.DiskSize = 64 << 30 }, Refused, disk.NotWhole},
		{"write protected", func(g *rig) { g.card.Locked = true }, Refused, disk.LockedCard},
		{"other serial", func(g *rig) { g.card.Serial = "1234-ABCE" }, Changed, ""},
		{"other size", func(g *rig) { g.card.Size -= 512 }, Changed, ""},
		{"other place on the disk", func(g *rig) { g.card.Offset += 512 }, Changed, ""},
		{"now exFAT", func(g *rig) { g.card.FS = "exFAT" }, Changed, ""},
		{"card gone", func(g *rig) { g.card.Device = "/dev/sdy1" }, NotFound, "card not found"},
		{"no autoexec.bin", func(g *rig) { g.auto = nil }, NoAutoexec, ""},
		{"another autoexec.bin", func(g *rig) { g.auto = mltest.Autoexec("e096932f9", 2) }, NoAutoexec, ""},
		{"no hash given", func(g *rig) { g.req.Autoexec = "" }, NoAutoexec, ""},
		{"empty job", func(g *rig) { g.req.Set = nil }, BadRequest, ""},
		{"unknown flag", func(g *rig) { g.req.Set = []bootsector.Flag{"XX"} }, BadRequest, ""},
		{"set and clear", func(g *rig) { g.req.Clear = g.req.Set }, BadRequest, ""},
		{"strange device", func(g *rig) { g.req.Device = "/dev/../etc/passwd" }, BadRequest, ""},
		{"strange name", func(g *rig) { g.req.Name = "../x" }, BadRequest, ""},
		{"script on a large card", func(g *rig) {
			g.req.Set = []bootsector.Flag{bootsector.Script}
			g.card.Size, g.card.DiskSize, g.req.Size = 60<<30, 64<<30, 60<<30
		}, Refused, disk.TooBig},
	} {
		g := newRig(t, "FAT32")
		c.change(g)
		if r := g.run(); r.Code != c.code || r.Detail != c.detail {
			t.Errorf("%s: %+v", c.name, r)
		}
		if g.open != 0 {
			t.Errorf("%s: the card was opened for writing", c.name)
		}
	}
	// and these are seen only in the sectors: opened, but never written
	for _, c := range []struct {
		name   string
		fs     string
		change func(g *rig)
		code   string
	}{
		{"exFAT with a bad checksum", "exFAT", func(g *rig) { g.raw.data[300] ^= 1 }, NotReadable},
		{"exFAT with a bad backup", "exFAT", func(g *rig) { g.raw.data[12*512+300] ^= 1 }, NotReadable},
		{"not a boot sector", "FAT32", func(g *rig) { g.raw.data = make([]byte, bootsector.AreaSize) }, NotReadable},
		{"other serial in the sector", "FAT32", func(g *rig) { g.raw.data[67] ^= 1 }, Changed},
		{"volume larger than the partition", "FAT32", func(g *rig) { g.raw.data[35] = 0x10 }, Changed},
		{"another file system in the sector", "FAT32", func(g *rig) { g.raw.data = mltest.BootArea("exFAT", 0x1234ABCD, 8<<30) }, Changed},
	} {
		g := newRig(t, c.fs)
		c.change(g)
		if r := g.run(); r.Code != c.code || g.raw.writes != 0 || !g.raw.closed {
			t.Errorf("%s: %+v, %d writes", c.name, r, g.raw.writes)
		}
	}
}

func TestWriteFaults(t *testing.T) {
	io := errors.New("i/o error")
	for n := 1; n <= 4; n++ {
		g := newRig(t, "exFAT")
		before := bytes.Clone(g.raw.data)
		g.raw.failAt, g.raw.failErr = n, io
		if r := g.run(); r.Code != WriteFailed || !bytes.Equal(g.raw.data, before) {
			t.Errorf("write %d fails: %+v, restored %v", n, r, bytes.Equal(g.raw.data, before))
		}
	}
	g := newRig(t, "exFAT")
	g.raw.failAt, g.raw.failErr, g.raw.failBack = 3, io, true
	if r := g.run(); r.Code != Damaged {
		t.Errorf("no way back: %+v", r)
	}
	g = newRig(t, "FAT32")
	g.raw.forget = true // a dying card: takes writes, keeps nothing
	if r := g.run(); r.Code != WriteFailed {
		t.Errorf("card keeps nothing: %+v", r)
	}
	g = newRig(t, "FAT32")
	g.raw.failAt, g.raw.failErr = 1, syscall.EPERM
	if r := g.run(); r.Code != Denied {
		t.Errorf("not allowed to write: %+v", r)
	}
	// without a backup nothing is written
	g = newRig(t, "FAT32")
	os.WriteFile(filepath.Join(g.req.Dir, "card-test.bin"), nil, 0o600)
	if r := g.run(); r.Code != WriteFailed || g.raw.writes != 0 {
		t.Errorf("backup not possible: %+v, %d writes", r, g.raw.writes)
	}
}

func TestArgs(t *testing.T) {
	g := newRig(t, "FAT32")
	g.req.Device = "/dev/nosuchdevice1" // never a real one
	g.req.Dir = filepath.Join(t.TempDir(), "with space 'and quote")
	os.Mkdir(g.req.Dir, 0o700)
	args := g.req.Args()
	if args[0] != "--card-helper" {
		t.Fatal(args)
	}
	if code := Main(args[1:]); code != 1 {
		t.Errorf("code %d", code)
	}
	var r Result
	b, err := os.ReadFile(filepath.Join(g.req.Dir, "card-test.json"))
	if err != nil || json.Unmarshal(b, &r) != nil || r.Code != NotFound {
		t.Errorf("%v %+v", err, r)
	}
	if code := Main([]string{"-device"}); code != 2 {
		t.Errorf("bad command line: %d", code)
	}
	if got, ok := readResult(g.req); !ok || !reflect.DeepEqual(got, r) {
		t.Errorf("result: %v %v", got, ok)
	}
}

func TestSaveStaysInside(t *testing.T) {
	dir, outside := t.TempDir(), t.TempDir()
	target := filepath.Join(outside, "x.bin")
	if err := os.Symlink(target, filepath.Join(dir, "card-test.bin")); err != nil {
		t.Skip("no symbolic links here")
	}
	if err := save(Request{Dir: dir, Name: "card-test"}, ".bin", []byte("x")); err == nil {
		t.Error("followed a link")
	}
	if _, err := os.Stat(target); err == nil {
		t.Error("written outside")
	}
}

func TestShellLine(t *testing.T) {
	got := shellLine([]string{"/home/a b/x", "it's", "", "-set", "A,B"})
	if want := `'/home/a b/x' 'it'\''s' '' -set A,B`; got != want {
		t.Errorf("%s", got)
	}
	if strings.Contains(shellLine([]string{"$(x)"}), " $") {
		t.Error("not quoted")
	}
}
