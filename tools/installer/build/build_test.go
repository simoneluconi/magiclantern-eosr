package main

import (
	"bytes"
	"crypto/sha256"
	"debug/macho"
	"debug/pe"
	"encoding/binary"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"testing"

	"mlinstaller/internal/selfupdate"
)

func goBuild(t *testing.T, system, arch string) []byte {
	t.Helper()
	out := filepath.Join(t.TempDir(), "x")
	cmd := exec.Command("go", "build", "-ldflags=-s -w", "-o", out, "..")
	cmd.Env = append(os.Environ(), "GOOS="+system, "GOARCH="+arch, "CGO_ENABLED=0")
	if b, err := cmd.CombinedOutput(); err != nil {
		t.Fatalf("%s", b)
	}
	b, err := os.ReadFile(out)
	if err != nil {
		t.Fatal(err)
	}
	return b
}

// Go's linker signs programs for Apple silicon itself. Signing one again in the same plain way must give the same
// bytes: it shows that the layout and the hashes are right.
func TestSameSignatureAsGo(t *testing.T) {
	prog := goBuild(t, "darwin", "arm64")
	at := bytes.LastIndex(prog, []byte{0xfa, 0xde, 0x0c, 0xc0})
	cd := prog[at+20:]
	ident := int(binary.BigEndian.Uint32(cd[20:]))
	id := string(cd[ident : ident+bytes.IndexByte(cd[ident:], 0)])
	got, err := sign(prog, id, nil, nil)
	if err != nil {
		t.Fatal(err)
	}
	if string(cd[12:16]) != string([]byte{0, 2, 0, 2}) { // Go adds the mark "made by the linker"
		t.Logf("flags of Go's signature: %x", cd[12:16])
	}
	want := bytes.Clone(prog)
	copy(want[at+20+12:], []byte{0, 0, 0, 2})
	if !bytes.Equal(got, want) {
		i := 0
		for i < min(len(got), len(want)) && got[i] == want[i] {
			i++
		}
		t.Errorf("differs at %#x (signature at %#x), sizes %d %d", i, at, len(got), len(want))
	}
}

// verify checks a signed program the way the system does.
func verify(t *testing.T, b []byte, info, seal []byte) {
	t.Helper()
	f, err := macho.NewFile(bytes.NewReader(b))
	if err != nil {
		t.Fatal(err)
	}
	link := f.Segment("__LINKEDIT")
	if link.Offset+link.Filesz != uint64(len(b)) || link.Memsz < link.Filesz {
		t.Errorf("the last segment ends at %d of %d", link.Offset+link.Filesz, len(b))
	}
	var off, size uint32
	for _, l := range f.Loads {
		if r := l.Raw(); binary.LittleEndian.Uint32(r) == 0x1d {
			off, size = binary.LittleEndian.Uint32(r[8:]), binary.LittleEndian.Uint32(r[12:])
		}
	}
	if int(off+size) != len(b) || off%16 != 0 {
		t.Fatalf("signature at %d+%d of %d", off, size, len(b))
	}
	s, be := b[off:], binary.BigEndian
	if be.Uint32(s) != 0xfade0cc0 || be.Uint32(s[8:]) != 3 {
		t.Fatalf("%x", s[:12])
	}
	cd := s[be.Uint32(s[16:]):]
	hashes, specials, pages, limit := be.Uint32(cd[16:]), be.Uint32(cd[24:]), be.Uint32(cd[28:]), be.Uint32(cd[32:])
	if limit != off || specials != 3 {
		t.Errorf("covers %d of %d, %d special", limit, off, specials)
	}
	slot := func(i int) []byte { a := int(hashes) + 32*i; return cd[a : a+32] }
	for i := range int(pages) {
		if h := sha256.Sum256(b[i*pageSize : min((i+1)*pageSize, int(limit))]); !bytes.Equal(h[:], slot(i)) {
			t.Fatalf("page %d", i)
		}
	}
	req := s[be.Uint32(s[24:]):]
	for i, data := range map[int][]byte{-1: info, -2: req[:12], -3: seal} {
		if h := sha256.Sum256(data); !bytes.Equal(h[:], slot(i)) {
			t.Errorf("special %d", i)
		}
	}
}

func TestMacApp(t *testing.T) {
	intel, arm := goBuild(t, "darwin", "amd64"), goBuild(t, "darwin", "arm64")
	files, err := macApp(intel, arm, "1.2.3")
	if err != nil {
		t.Fatal(err)
	}
	get := map[string][]byte{}
	for _, f := range files {
		get[f.name] = f.data
	}
	fat, err := macho.NewFatFile(bytes.NewReader(get["Contents/MacOS/"+executable]))
	if err != nil {
		t.Fatal(err)
	}
	if len(fat.Arches) != 2 || fat.Arches[0].Cpu != macho.CpuAmd64 || fat.Arches[1].Cpu != macho.CpuArm64 {
		t.Errorf("%+v", fat.Arches)
	}
	for _, a := range fat.Arches {
		part := get["Contents/MacOS/"+executable][a.Offset : a.Offset+a.Size]
		verify(t, part, get["Contents/Info.plist"], get["Contents/_CodeSignature/CodeResources"])
		for _, l := range a.Loads {
			if r := l.Raw(); binary.LittleEndian.Uint32(r) == 0x32 { // LC_BUILD_VERSION
				v := binary.LittleEndian.Uint32(r[12:])
				t.Logf("%v needs macOS %d.%d", a.Cpu, v>>16, v>>8&0xff)
				if v>>16 != 13 {
					t.Error("LSMinimumSystemVersion in mac.go must say the same")
				}
			}
		}
	}
}

// What is published can be put in place by the program itself.
func TestUpdatesItself(t *testing.T) {
	dir := t.TempDir()
	elf := append([]byte("\x7fELF"), make([]byte, 5000)...)
	if err := selfupdate.UnpackLinux(linuxTar(elf), dir+"/program"); err != nil {
		t.Fatal(err)
	}
	if b, _ := os.ReadFile(dir + "/program"); !bytes.Equal(b, elf) {
		t.Error("another program")
	}
	files := []appFile{{"Contents/Info.plist", 0o644, []byte("info")}, {"Contents/MacOS/" + executable, 0o755, []byte("program")}}
	if err := selfupdate.UnpackMac(macZip(files), dir+"/My name.app"); err != nil {
		t.Fatal(err)
	}
	for _, f := range files {
		b, err := os.ReadFile(dir + "/My name.app/" + f.name)
		i, err2 := os.Stat(dir + "/My name.app/" + f.name)
		if err != nil || err2 != nil || !bytes.Equal(b, f.data) || runtime.GOOS != "windows" && i.Mode().Perm() != f.mode {
			t.Errorf("%s: %v %v", f.name, err, i)
		}
	}
}

func TestWindowsResource(t *testing.T) {
	f, err := pe.NewFile(bytes.NewReader(windowsResource("1.2.3")))
	if err != nil {
		t.Fatal(err)
	}
	if len(f.Sections) != 1 || f.Sections[0].Name != ".rsrc" || len(f.Sections[0].Relocs) != 7 || len(f.Symbols) != 1 {
		t.Errorf("%+v", f.Sections)
	}
}
