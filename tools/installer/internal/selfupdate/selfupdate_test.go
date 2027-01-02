package selfupdate

import (
	"archive/tar"
	"archive/zip"
	"bytes"
	"compress/gzip"
	"errors"
	"io/fs"
	"os"
	"path/filepath"
	"testing"

	"mlinstaller/project"
)

func zipped(t *testing.T, files map[string]fs.FileMode) []byte {
	var out bytes.Buffer
	z := zip.NewWriter(&out)
	for n, mode := range files {
		h := &zip.FileHeader{Name: n}
		h.SetMode(mode)
		w, err := z.CreateHeader(h)
		if err != nil {
			t.Fatal(err)
		}
		w.Write([]byte("data"))
	}
	z.Close()
	return out.Bytes()
}

func TestUnpackMac(t *testing.T) {
	app := project.This.AppName() + ".app/"
	dir := t.TempDir()
	good := map[string]fs.FileMode{app + "Contents/MacOS/installer": 0o755, app + "Contents/Info.plist": 0o666, "__MACOSX/x": 0o644, "../outside": 0o644}
	if err := UnpackMac(zipped(t, good), dir+"/ok.app"); err != nil {
		t.Fatal(err)
	}
	for i, bad := range []map[string]fs.FileMode{
		{app + "../x": 0o644}, {app + "Contents/../../../x": 0o644}, {app + `..\x`: 0o644}, {app + "/etc/x": 0o644}, {app + "Contents//x": 0o644},
		{app + "Contents/link": fs.ModeSymlink | 0o777}, {app + "pipe": fs.ModeNamedPipe | 0o644}, {"Other.app/Contents/x": 0o644}, {},
	} {
		if err := UnpackMac(zipped(t, bad), filepath.Join(dir, "bad", "deep.app")); !errors.Is(err, errFormat) {
			t.Errorf("%d: %v", i, err)
		}
		os.RemoveAll(dir + "/bad")
	}
	whole := zipped(t, good)
	for _, n := range []int{0, 10, len(whole) / 2, len(whole) - 1} {
		if UnpackMac(whole[:n], dir+"/short.app") == nil {
			t.Errorf("%d bytes accepted", n)
		}
	}
	list, _ := os.ReadDir(dir)
	if len(list) != 1 {
		t.Errorf("left: %v", list)
	}
}

func TestUnpackLinux(t *testing.T) {
	pack := func(name string, kind byte, b []byte) []byte {
		var out bytes.Buffer
		gz := gzip.NewWriter(&out)
		tw := tar.NewWriter(gz)
		tw.WriteHeader(&tar.Header{Name: "../../README", Typeflag: tar.TypeReg, Mode: 0o644, Size: 2})
		tw.Write([]byte("hi"))
		h := &tar.Header{Name: name, Typeflag: kind, Mode: 0o644, Size: int64(len(b))}
		if kind == tar.TypeSymlink {
			h.Linkname, h.Size, b = "/bin/sh", 0, nil
		}
		tw.WriteHeader(h)
		tw.Write(b)
		tw.Close()
		gz.Close()
		return out.Bytes()
	}
	elf := append([]byte("\x7fELF"), make([]byte, 9000)...)
	to := filepath.Join(t.TempDir(), "p")
	good := pack(project.This.Program, tar.TypeReg, elf)
	for i, bad := range [][]byte{nil, []byte("hello"), good[:len(good)/2], pack("../"+project.This.Program, tar.TypeReg, elf), pack(project.This.Program, tar.TypeSymlink, nil), pack(project.This.Program, tar.TypeReg, []byte("#!/bin/sh"))} {
		if err := UnpackLinux(bad, to); !errors.Is(err, errFormat) {
			t.Errorf("%d: %v", i, err)
		}
		if _, err := os.Lstat(to); err == nil {
			t.Fatalf("%d: a file was written", i)
		}
	}
	if err := UnpackLinux(good, to); err != nil {
		t.Fatal(err)
	}
}

// The replacement on this system, with files that say who they are.
func TestSwap(t *testing.T) {
	dir := t.TempDir()
	path, note := filepath.Join(dir, "My program.exe"), filepath.Join(t.TempDir(), "note")
	put := func(p, s string) {
		if err := os.WriteFile(p, []byte(s), 0o755); err != nil {
			t.Fatal(err)
		}
	}
	is := func(what, want string, files int) {
		t.Helper()
		b, _ := os.ReadFile(path)
		if list, _ := os.ReadDir(dir); string(b) != want || len(list) != files {
			t.Errorf("%s: %q, %v", what, b, list)
		}
	}
	put(path, "old")
	info, _ := os.Stat(path)
	prepare := func() *Change {
		t.Helper()
		info, _ = os.Stat(path)
		c, err := Prepare(Place{path: path, info: info}, note)
		if err != nil {
			t.Fatal(err)
		}
		put(c.fresh, "new")
		return c
	}
	prepare().Drop()
	is("given up", "old", 1)

	c := prepare()
	if err := c.Swap(); err != nil {
		t.Fatal(err)
	}
	if b, _ := os.ReadFile(path); string(b) != "new" {
		t.Error("not replaced")
	}
	if err := c.Back(); err != nil {
		t.Fatal(err)
	}
	c.Drop()
	is("gone back", "old", 1)

	prepare() // the computer stops during the download
	Tidy(note, 0)
	is("next start", "old", 1)

	c = prepare()
	os.Rename(path, c.old) // the computer stops between two renames
	Tidy(note, 0)
	is("next start, the program was away", "old", 1)

	c = prepare()
	c.Swap()
	c.Done()
	Tidy(note, 0)
	is("updated", "new", 1)

	c = prepare()
	c.Swap()
	c.Done()
	moved := filepath.Join(t.TempDir(), "x")
	os.Rename(path, moved) // the user has moved the new one
	Tidy(note, 0)
	is("moved away", "", 0)
	if _, err := os.Stat(note); err == nil {
		t.Error("the note is still there")
	}

	put(path, "another one")
	if _, err := Prepare(Place{path: path, info: info}, note); !errors.Is(err, ErrPlace) {
		t.Errorf("replaced a file that isn't this program: %v", err)
	}
	// a note that isn't ours removes nothing
	os.WriteFile(note, []byte(`{"Place":"/x","Stage":"`+filepath.ToSlash(dir)+`","Old":"`+filepath.ToSlash(path)+`","Done":true}`), 0o600)
	Tidy(note, 0)
	is("a strange note", "another one", 1)
}
