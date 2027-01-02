package cardfiles

import (
	"errors"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"testing"

	"mlinstaller/cameras"
	"mlinstaller/internal/disk"
	"mlinstaller/internal/mlfiles"
	"mlinstaller/internal/mltest"
)

var r6 = cameras.ByID("R6.190")

const oldCommit, newCommit = "5367574b6", "e096932f9" // v0.6.2 and v0.6.3

// pkgs gives two releases: the real v0.6.2 and v0.6.3 if MLI_TEST_ZIPS has the folder with their zips, or small
// ones made here.
func pkgs(t *testing.T) (old, new *mlfiles.Package) {
	open := func(data []byte) *mlfiles.Package {
		p, err := mlfiles.OpenPackage(data, nil)
		if err != nil {
			t.Fatal(err)
		}
		return p
	}
	if dir := os.Getenv("MLI_TEST_ZIPS"); dir != "" {
		read := func(v string) *mlfiles.Package {
			b, err := os.ReadFile(filepath.Join(dir, "magiclantern-eosr-R6-1.9.0-v"+v+".zip"))
			if err != nil {
				t.Fatal(err)
			}
			return open(b)
		}
		return read("0.6.2"), read("0.6.3")
	}
	of := mltest.Files(oldCommit, 1)
	of["ML/modules/arkanoid.mo"] = []byte("dropped later")
	of["ML/modules/pic_view.hid"] = nil
	nf := mltest.Files(newCommit, 2)
	nf["ML/modules/pic_view.mo"] = []byte("no longer hidden")
	return open(mltest.Zip(of)), open(mltest.Zip(nf))
}

func write(t *testing.T, root, name, text string) {
	t.Helper()
	p := filepath.Join(root, name)
	os.MkdirAll(filepath.Dir(p), 0o777)
	if err := os.WriteFile(p, []byte(text), 0o666); err != nil {
		t.Fatal(err)
	}
}

func inspect(t *testing.T, root string) State {
	t.Helper()
	s, err := Inspect(root)
	if err != nil {
		t.Fatal(err)
	}
	return s
}

func install(t *testing.T, root string, p *mlfiles.Package) Result {
	t.Helper()
	c := &Copier{Root: root, Pkg: p}
	r, err := c.Run()
	if err != nil {
		t.Fatal(err)
	}
	if err := c.Complete(""); err != nil {
		t.Fatal(err)
	}
	return r
}

func always() error { return nil }

// the user's things, which must come out of everything unchanged
var users = map[string]string{
	"DCIM/100CANON/IMG_0001.CR3": "photo", "ML/SETTINGS/magic.cfg": "my settings", "ML/SETTINGS/lua.en": "",
	"ML/LOGS/CRASH00.LOG": "log", "ML/cropmks/mine.bmp": "my frame", "ML/scripts/mine.lua": "my script",
	"ML/modules/mine.mo": "my module", "notes.txt": "x",
}

func addUsers(t *testing.T, root string) {
	for n, s := range users {
		write(t, root, n, s)
	}
}

func checkUsers(t *testing.T, root, when string) {
	t.Helper()
	for n, s := range users {
		if b, err := os.ReadFile(filepath.Join(root, n)); err != nil || string(b) != s {
			t.Errorf("%s: %s changed: %v", when, n, err)
		}
	}
}

func checkWhole(t *testing.T, root string, p *mlfiles.Package, when string) {
	t.Helper()
	bad, err := (&Copier{Root: root, Pkg: p}).Missing()
	if err != nil || len(bad) > 0 {
		t.Errorf("%s: %d files differ, %v", when, len(bad), err)
	}
	if s := inspect(t, root); s.Kind != Ready || mlfiles.VersionOf(s.Port, s.Autoexec.Commit, nil) != p.Version {
		t.Errorf("%s: %+v", when, s)
	}
	for _, n := range []string{stageName, "ML/INSTALL.NEW", "INSTALL.NEW"} {
		if exists(path(root, n)) {
			t.Errorf("%s: %s left behind", when, n)
		}
	}
}

func TestInstallAndUpdate(t *testing.T) {
	old, new := pkgs(t)
	root := t.TempDir()
	os.MkdirAll(filepath.Join(root, "DCIM/100CANON"), 0o777)
	if s := inspect(t, root); s.Kind != Plain || !s.CameraFormat || !s.Empty {
		t.Errorf("fresh card: %+v", s)
	}
	install(t, root, old)
	checkWhole(t, root, old, "installed")
	addUsers(t, root)
	if s := inspect(t, root); s.Empty || !s.RanBefore || s.Autoexec.Commit != oldCommit {
		t.Errorf("used card: %+v", s)
	}
	if err := (&Copier{Root: root, Pkg: old}).Complete("1234-ABCD"); err != nil {
		t.Error(err)
	}

	r := install(t, root, new)
	checkWhole(t, root, new, "updated")
	checkUsers(t, root, "updated")
	if n := len(r.Written); n < 3 || r.Written[n-1] != r6.Symbols || r.Written[n-2] != "autoexec.bin" {
		t.Errorf("order: %v", r.Written)
	}
	for _, n := range r.Removed {
		if old.Get(n) == nil {
			t.Errorf("removed %s, which was never ours", n)
		}
	}
	t.Logf("update: %d files written, removed %v", len(r.Written), r.Removed)
	if s := inspect(t, root); s.FlagsOn != "1234-ABCD" {
		t.Error("the note about the flags is lost")
	}

	if r := install(t, root, new); len(r.Written)+len(r.Removed) != 0 {
		t.Errorf("the newest again: %+v", r)
	}
	checkUsers(t, root, "again")
}

// The card is pulled before every single change, in turn. The autoexec.bin on it must always be a whole one,
// and the next run must see what happened and finish.
func TestInterrupted(t *testing.T) {
	old, new := pkgs(t)
	for _, repair := range []bool{false, true} {
		for stop := 0; ; stop++ {
			root := t.TempDir()
			install(t, root, old)
			addUsers(t, root)
			if repair {
				os.Remove(filepath.Join(root, "autoexec.bin"))
			}
			pulled := errors.New("pulled")
			n, at := 0, ""
			c := &Copier{Root: root, Pkg: new, Fault: func(step string) error {
				if n++; n > stop {
					at = step
					return pulled
				}
				return nil
			}}
			_, err := c.Run()
			if err == nil {
				if stop < 8 {
					t.Errorf("only %d steps", stop)
				}
				break
			}
			if !errors.Is(err, pulled) {
				t.Fatal(err)
			}
			s := inspect(t, root)
			checkUsers(t, root, at)
			auto := mlfiles.VersionOf(s.Port, s.Autoexec.Commit, nil)
			switch {
			case repair && !s.Autoexec.Whole && s.Kind != Broken, repair && s.Autoexec.Whole && s.Kind != Unfinished:
				t.Errorf("repair stopped at %q: %+v", at, s)
			case !repair && (!s.Autoexec.Whole || auto != old.Version && auto != new.Version):
				t.Errorf("stopped at %q: autoexec.bin is not whole", at)
			case !repair && at != "start" && s.Kind != Unfinished:
				t.Errorf("stopped at %q: not recognised, %s", at, s.Kind)
			case !repair && (at == "finish" || at == "move "+r6.Symbols) != (auto == new.Version):
				t.Errorf("stopped at %q with %s", at, auto)
			}
			checkOneVersion(t, root, at, old, new)
			install(t, root, new)
			checkWhole(t, root, new, "finished after "+at)
			checkUsers(t, root, "finished after "+at)
		}
	}
}

// checkOneVersion: Magic Lantern links its modules with the addresses in the symbol file. If there is one, then it,
// autoexec.bin and all the modules are of the same version.
func checkOneVersion(t *testing.T, root, at string, versions ...*mlfiles.Package) {
	t.Helper()
	sym, err := os.ReadFile(path(root, r6.Symbols))
	if err != nil {
		return // no modules are loaded
	}
	for _, p := range versions {
		if string(sym) != string(p.Get(r6.Symbols).Data) {
			continue
		}
		auto, err := os.ReadFile(path(root, "autoexec.bin"))
		if err == nil && string(auto) != string(p.Get("autoexec.bin").Data) {
			t.Errorf("stopped at %q: autoexec.bin and the symbols are of two versions", at)
		}
		for _, f := range p.Files {
			if strings.HasPrefix(f.Name, "ML/modules/") {
				if b, err := os.ReadFile(path(root, f.Name)); err != nil || string(b) != string(f.Data) {
					t.Errorf("stopped at %q: %s is of another version", at, f.Name)
				}
			}
		}
		return
	}
	t.Errorf("stopped at %q: unknown symbols", at)
}

// The flags still have to be written: the card stays unfinished, also if Magic Lantern had run from it before.
func TestNeedFlags(t *testing.T) {
	_, new := pkgs(t)
	root := t.TempDir()
	c := &Copier{Root: root, Pkg: new}
	if _, err := c.Run(); err != nil {
		t.Fatal(err)
	}
	if s := inspect(t, root); s.Kind != Unfinished {
		t.Errorf("before the flags: %s", s.Kind)
	}
	c.Complete("1234-ABCD")
	addUsers(t, root)
	card := disk.Card{Serial: "1234-ABCD"}
	if s := inspect(t, root); s.Kind != Ready || Flags(card, s, nil) != "on" {
		t.Errorf("complete: %+v", s)
	}
	c.NeedFlags()
	if s := inspect(t, root); s.Kind != Unfinished || Flags(card, s, nil) != "unknown" {
		t.Errorf("flags to write: %+v", s)
	}
	install(t, root, new)
	if s := inspect(t, root); s.Kind != Ready || s.NeedFlags {
		t.Errorf("complete again: %+v", s)
	}
}

// Another card is there: nothing more is written, whatever the step.
func TestAnotherCard(t *testing.T) {
	old, new := pkgs(t)
	for stop := 0; ; stop++ {
		root := t.TempDir()
		install(t, root, old)
		n, after := 0, 0
		c := &Copier{Root: root, Pkg: new}
		c.Fault = func(string) error {
			if n > stop {
				after++
			}
			return nil
		}
		c.Still = func() error {
			if n++; n > stop {
				return disk.ErrChanged
			}
			return nil
		}
		_, err := c.Run()
		if after > 0 {
			t.Errorf("goes on after %d", stop)
		}
		if err == nil {
			break
		}
		if !errors.Is(err, disk.ErrChanged) {
			t.Fatal(err)
		}
	}
}

// The copy is cut in the middle of a file, as a real pulled card leaves it.
func TestHalfWritten(t *testing.T) {
	old, new := pkgs(t)
	root := t.TempDir()
	install(t, root, old)
	write(t, root, stageName+"/0000.NEW", "half a fi")
	writeMarker(root, marker{State: "updating"})
	if s := inspect(t, root); s.Kind != Unfinished {
		t.Errorf("%+v", s)
	}
	install(t, root, new)
	checkWhole(t, root, new, "finished")
}

func TestBroken(t *testing.T) {
	old, new := pkgs(t)
	whole := old.Get("autoexec.bin").Data
	flip := append([]byte{}, whole...)
	flip[5000] ^= 4
	for name, b := range map[string][]byte{"missing": nil, "empty": {}, "cut": whole[:70000], "changed": flip, "zeros": make([]byte, len(whole))} {
		root := t.TempDir()
		install(t, root, old)
		addUsers(t, root)
		p := filepath.Join(root, "autoexec.bin")
		if os.Remove(p); b != nil {
			os.WriteFile(p, b, 0o666)
		}
		if s := inspect(t, root); s.Kind != Broken {
			t.Errorf("%s: %s", name, s.Kind)
		}
		install(t, root, new)
		checkWhole(t, root, new, name)
		checkUsers(t, root, name)
	}
	// no symbol file: starts, but with a warning
	root := t.TempDir()
	install(t, root, old)
	os.Remove(path(root, r6.Symbols))
	if s := inspect(t, root); s.Kind != Unfinished {
		t.Errorf("no sym: %s", s.Kind)
	}
}

func TestUnknownAndOther(t *testing.T) {
	_, new := pkgs(t)
	root := t.TempDir()
	for n, b := range mltest.Files("0123456ab", 9) {
		write(t, root, n, string(b))
	}
	s := inspect(t, root)
	if s.Kind != Ready || mlfiles.VersionOf(s.Port, s.Autoexec.Commit, nil) != "" || s.Autoexec.Built != "2027-01-01" {
		t.Errorf("unknown build: %+v", s)
	}
	install(t, root, new)
	checkWhole(t, root, new, "from unknown")

	root = t.TempDir()
	write(t, root, "autoexec.bin", strings.Replace(string(mltest.Autoexec("0123456ab", 9)), "Camera   : R6\n", "Camera   : R \n", 1))
	write(t, root, "ML/modules/R_180.sym", "x")
	if s := inspect(t, root); s.Kind != Other {
		t.Errorf("other camera: %s", s.Kind)
	}
	if _, err := (&Copier{Root: root, Pkg: new}).Run(); err != ErrOther {
		t.Errorf("other camera: %v", err)
	}
	if exists(path(root, r6.Symbols)) {
		t.Error("other camera: written")
	}
}

// A second camera, with two firmwares, that exists only here.
func withTestCameras(t *testing.T) (x100, x110 *cameras.Port) {
	more, err := cameras.Load(os.DirFS("../../cameras/testports"))
	if err != nil {
		t.Fatal(err)
	}
	before := cameras.All
	cameras.All = append(append([]*cameras.Port{}, before...), more...)
	t.Cleanup(func() { cameras.All = before })
	return cameras.ByID("X1.100"), cameras.ByID("X1.110")
}

func TestSeveralCameras(t *testing.T) {
	_, forR6 := pkgs(t)
	x100, x110 := withTestCameras(t)
	pkg := func(firmware string, seed int64) *mlfiles.Package {
		p, err := mlfiles.OpenPackage(mltest.Zip(mltest.FilesFor("X1", firmware, "0123456ab", seed)), nil)
		if err != nil {
			t.Fatal(err)
		}
		return p
	}
	a, b := pkg("100", 5), pkg("110", 6)
	if a.Port != x100 || b.Port != x110 || forR6.Port != r6 {
		t.Fatal("the zip is for another camera")
	}
	// each camera is told from the others, and one doesn't touch the card of another
	root := t.TempDir()
	install(t, root, forR6)
	if s := inspect(t, root); s.Port != r6 || s.Kind != Ready {
		t.Errorf("%+v", s)
	}
	if _, err := (&Copier{Root: root, Pkg: a}).Run(); err != ErrOther {
		t.Errorf("X1 on the card of an R6: %v", err)
	}
	checkWhole(t, root, forR6, "after that")
	root = t.TempDir()
	install(t, root, a)
	addUsers(t, root)
	if _, err := (&Copier{Root: root, Pkg: forR6}).Run(); err != ErrOther {
		t.Errorf("R6 on the card of an X1: %v", err)
	}
	// without autoexec.bin we still know whose card it is
	for _, hide := range []string{"autoexec.bin", "ML/installer.json"} {
		os.Remove(path(root, hide))
		if s := inspect(t, root); s.Port != x100 || s.Kind != Broken {
			t.Errorf("without %s: %+v", hide, s)
		}
	}
	install(t, root, a)
	// the same camera gets a new firmware. Pulled at any moment: never two kinds of symbols and modules
	for stop := 0; ; stop++ {
		root := t.TempDir()
		install(t, root, a)
		n, at := 0, ""
		c := &Copier{Root: root, Pkg: b, Fault: func(step string) error {
			if n++; n > stop {
				at = step
				return errors.New("pulled")
			}
			return nil
		}}
		if _, err := c.Run(); err == nil {
			break
		}
		if s := inspect(t, root); at != "start" && s.Port != x110 {
			t.Errorf("stopped at %q: would be finished for %s", at, s.Port.ID)
		}
		if exists(path(root, x100.Symbols)) && exists(path(root, x110.Symbols)) {
			t.Errorf("stopped at %q: symbols for two firmwares", at)
		}
		if b, _ := os.ReadFile(path(root, x100.Symbols)); b != nil {
			for _, f := range a.Files {
				if got, _ := os.ReadFile(path(root, f.Name)); string(got) != string(f.Data) {
					t.Errorf("stopped at %q: %s is not of the old firmware", at, f.Name)
				}
			}
		}
		install(t, root, b)
		checkWhole(t, root, b, "finished after "+at)
	}
	install(t, root, b)
	checkWhole(t, root, b, "another firmware")
	checkUsers(t, root, "another firmware")
	if s := inspect(t, root); s.Port != x110 || exists(path(root, x100.Symbols)) {
		t.Errorf("another firmware: %+v", s)
	}
}

func TestKnownFlags(t *testing.T) {
	yes, no := true, false
	c := disk.Card{Serial: "1234-ABCD"}
	for _, x := range []struct {
		want  string
		both  *bool
		state State
		label string
	}{
		{"on", &yes, State{}, ""}, {"off", &no, State{FlagsOn: "1234-ABCD", RanBefore: true}, ""},
		{"on", nil, State{FlagsOn: "1234-ABCD"}, ""}, {"unknown", nil, State{FlagsOn: "FFFF-0000"}, ""}, // formatted since
		{"on", nil, State{}, "EOS_DEVELOP"}, {"likely", nil, State{RanBefore: true}, ""}, {"off", nil, State{}, "EOS_DIGITAL"},
		{"unknown", nil, State{}, ""}, {"unknown", nil, State{RanBefore: true, NeedFlags: true, FlagsOn: "1234-ABCD"}, ""},
	} {
		c.BootLabel = x.label
		if got := Flags(c, x.state, x.both); got != x.want {
			t.Errorf("%+v: %s", x, got)
		}
	}
}

func TestScript(t *testing.T) {
	root := t.TempDir()
	write(t, root, "BOOTFLAG.TXT", "fw signature: 0xe95feb0e (expected 0xe95feb0e)\nEnableBootDisk() called\n")
	if s := inspect(t, root); s.Bootflag != "ok" {
		t.Errorf("%+v", s)
	}
	if err := PrepareScript(root, r6, always); err != nil {
		t.Fatal(err)
	}
	if s := inspect(t, root); s.Bootflag != "" || s.Script || exists(path(root, "script.req")) || !exists(path(root, "extend.m")) {
		t.Errorf("looks finished before the card is marked: %+v", s)
	}
	if err := WriteScript(root, r6, always); err != nil {
		t.Fatal(err)
	}
	if s := inspect(t, root); s.Bootflag != "" || !s.Script || !s.Empty {
		t.Errorf("an old answer must not stay: %+v", s)
	}
	for text, want := range map[string]string{
		"": "partial", "fw signature: 0x1 (exp": "partial",
		"fw signature: 0x00000001 (expected 0xe95feb0e)\nsignature mismatch, boot flag NOT changed\n": "mismatch",
		"fw signature: 0xe95feb0e (expected 0xe95feb0e)\nEnableBootDisk() called\n":                   "ok",
		"shopping list": "",
	} {
		write(t, root, "BOOTFLAG.TXT", text)
		if got := readAnswer(root, r6); got != want {
			t.Errorf("%q: %q", text, got)
		}
	}
	write(t, root, "extend.m", "somebody else's script")
	write(t, root, "BOOTFLAG.TXT", "fw signature: 1\nEnableBootDisk() called")
	if err := RemoveScript(root, always); err != nil {
		t.Fatal(err)
	}
	if !exists(path(root, "extend.m")) || exists(path(root, "script.req")) || exists(path(root, "BOOTFLAG.TXT")) {
		t.Error("removed the wrong files")
	}
}

func TestLocalCopiesOfTheRepository(t *testing.T) {
	repo := os.Getenv("MLI_TEST_REPO")
	if repo == "" {
		t.Skip("MLI_TEST_REPO is not set")
	}
	for a, b := range map[string]string{"../../cameras/R6.190/unlock/script.req": "tools/r6/bootflag-enable/script.req", "../../cameras/R6.190/unlock/extend.m": "tools/r6/bootflag-enable/extend.m",
		"../../testdata/edit_card_flags.py": "tools/card-flags/edit_card_flags.py"} {
		x, err1 := os.ReadFile(a)
		y, err2 := os.ReadFile(filepath.Join(repo, b))
		if err1 != nil || err2 != nil || strings.ReplaceAll(string(x), "\r", "") != strings.ReplaceAll(string(y), "\r", "") {
			t.Errorf("%s differs from the repository", a)
		}
	}
	// every module name that the platform ships is known
	for _, f := range []string{"modules.included", "modules.hidden"} {
		b, err := os.ReadFile(filepath.Join(repo, "platform/R6.190", f))
		if err != nil {
			t.Fatal(err)
		}
		var miss []string
		for _, m := range strings.Split(string(b), "\n") {
			m = strings.TrimSpace(m)
			if m != "" && !strings.HasPrefix(m, "#") && !r6.Ours(m+".mo") {
				miss = append(miss, m)
			}
		}
		sort.Strings(miss)
		if len(miss) > 0 {
			t.Errorf("%s: add to cameras/R6.190/modules.txt: %v", f, miss)
		}
	}
}
