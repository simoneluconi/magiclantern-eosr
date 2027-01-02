package bootsector

import (
	"bytes"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The reference is edit_card_flags.py of the project, run on copies of the same images.

func tool(t *testing.T, names ...string) string {
	t.Helper()
	for _, n := range names {
		if p, err := exec.LookPath(n); err == nil {
			return p
		}
		if p := "/usr/sbin/" + n; exists(p) {
			return p
		}
	}
	t.Skipf("%s is not installed", names[0])
	return ""
}

func exists(p string) bool { _, err := os.Stat(p); return err == nil }

type image struct {
	name string
	size int64
	mkfs []string
	fsck []string
}

var images = []image{
	{"fat32-8g", 8 << 30, []string{"mkfs.vfat", "-F", "32", "-n", "EOS_DIGITAL"}, []string{"fsck.vfat", "-n"}},
	{"fat32-32g", 32 << 30, []string{"mkfs.vfat", "-F", "32", "-s", "64"}, []string{"fsck.vfat", "-n"}},
	{"exfat-64g", 64 << 30, []string{"mkfs.exfat"}, []string{"fsck.exfat", "-n"}},
	{"exfat-256g", 256 << 30, []string{"mkfs.exfat"}, []string{"fsck.exfat", "-n"}},
}

func makeImage(t *testing.T, im image) string {
	t.Helper()
	p := filepath.Join(t.TempDir(), im.name+".img")
	f, err := os.Create(p)
	if err != nil {
		t.Fatal(err)
	}
	if err := f.Truncate(im.size); err != nil {
		t.Fatal(err)
	}
	f.Close()
	if out, err := exec.Command(tool(t, im.mkfs[0]), append(im.mkfs[1:], p)...).CombinedOutput(); err != nil {
		t.Fatalf("%v: %s", err, out)
	}
	return p
}

func readArea(t *testing.T, p string) []byte {
	t.Helper()
	f, err := os.Open(p)
	if err != nil {
		t.Fatal(err)
	}
	defer f.Close()
	b := make([]byte, AreaSize)
	if _, err := f.ReadAt(b, 0); err != nil {
		t.Fatal(err)
	}
	return b
}

// python runs the reference on a file with these first sectors, and returns the new ones.
func python(t *testing.T, area []byte, args ...string) ([]byte, string, error) {
	t.Helper()
	p := filepath.Join(t.TempDir(), "ref.img")
	if err := os.WriteFile(p, area, 0o600); err != nil {
		t.Fatal(err)
	}
	script, _ := filepath.Abs("../../testdata/edit_card_flags.py")
	out, err := exec.Command(tool(t, "python3"), append([]string{"-I", script, p}, args...)...).CombinedOutput()
	got, rerr := os.ReadFile(p)
	if rerr != nil {
		t.Fatal(rerr)
	}
	return got, string(out), err
}

func TestSameAsPython(t *testing.T) {
	for _, im := range images {
		t.Run(im.name, func(t *testing.T) {
			p := makeImage(t, im)
			fresh := readArea(t, p)
			in, err := Parse(fresh)
			if err != nil {
				t.Fatal(err)
			}
			if in.Bytes > im.size || in.Bytes < im.size/10*9 || in.Serial == 0 {
				t.Errorf("size %d, serial %x", in.Bytes, in.Serial)
			}
			boot := []Flag{EOSDevelop, Bootdisk}
			cases := []struct {
				name       string
				before     []string // flags set by the reference first
				set, clear []Flag
				args       []string
			}{
				{"boot", nil, boot, nil, []string{"--eos-develop", "--bootdisk"}},
				{"one", nil, []Flag{Bootdisk}, nil, []string{"--bootdisk"}},
				{"again", []string{"--eos-develop", "--bootdisk"}, boot, nil, []string{"--eos-develop", "--bootdisk"}},
				{"second", []string{"--bootdisk"}, boot, nil, []string{"--eos-develop", "--bootdisk"}},
				{"clear all", []string{"--eos-develop", "--bootdisk", "--script"}, nil, AllFlags, []string{"--remove-unused-flags"}},
			}
			if in.FS == FAT32 {
				cases = append(cases, []struct {
					name       string
					before     []string
					set, clear []Flag
					args       []string
				}{
					{"script", nil, []Flag{Script}, nil, []string{"--script"}},
					{"script to boot", []string{"--script", "--eos-develop", "--bootdisk"}, boot, []Flag{Script}, []string{"--eos-develop", "--bootdisk", "--remove-unused-flags"}},
					{"boot to script", []string{"--script", "--eos-develop", "--bootdisk"}, []Flag{Script}, boot, []string{"--script", "--remove-unused-flags"}},
				}...)
			}
			for _, c := range cases {
				before := fresh
				if c.before != nil {
					var err error
					var out string
					if before, out, err = python(t, fresh, c.before...); err != nil {
						t.Fatal(out)
					}
				}
				want, out, err := python(t, before, c.args...)
				if err != nil {
					t.Fatal(out)
				}
				got, err := Apply(before, c.set, c.clear)
				if err != nil {
					t.Errorf("%s: %v", c.name, err)
					continue
				}
				if !bytes.Equal(got, want) {
					t.Errorf("%s: differs from edit_card_flags.py in sectors %v", c.name, Changed(got, want))
				}
				after, err := Parse(got)
				if err != nil {
					t.Errorf("%s: %v", c.name, err)
				}
				for _, f := range c.set {
					if !after.Flags[f] {
						t.Errorf("%s: %s not seen", c.name, f)
					}
				}
				for _, f := range c.clear {
					if after.Flags[f] {
						t.Errorf("%s: %s still there", c.name, f)
					}
				}
				twice, err := Apply(got, c.set, c.clear)
				if err != nil || len(Changed(got, twice)) != 0 {
					t.Errorf("%s: a second run changes something", c.name)
				}
			}

			// clearing what isn't there touches nothing (the reference would blank the volume label)
			if got, err := Apply(fresh, nil, AllFlags); err != nil || !bytes.Equal(got, fresh) {
				t.Errorf("clearing absent flags changed the card: %v", err)
			}

			// a real write into the image, then the file system check: same verdict as for the untouched card,
			// and for the card written by the reference
			check := func(area []byte) string {
				f, err := os.OpenFile(p, os.O_RDWR, 0)
				if err != nil {
					t.Fatal(err)
				}
				f.WriteAt(area, 0)
				f.Close()
				out, err := exec.Command(tool(t, im.fsck[0]), append(im.fsck[1:], p)...).CombinedOutput()
				code := "ok"
				if err != nil {
					code = err.Error()
				}
				return code + "\n" + strings.ReplaceAll(string(out), p, "IMG")
			}
			set, _ := Apply(fresh, boot, nil)
			ref, _, _ := python(t, fresh, "--eos-develop", "--bootdisk")
			clean, mine, theirs := check(fresh), check(set), check(ref)
			if mine != theirs {
				t.Errorf("fsck says something else than for edit_card_flags.py:\n%s\n%s", mine, theirs)
			}
			if !strings.HasPrefix(clean, "ok") {
				t.Errorf("fsck before:\n%s", clean)
			}
			if in.FS == ExFAT && !strings.HasPrefix(mine, "ok") {
				t.Errorf("fsck after the flags:\n%s", mine)
			}
			// On FAT32 EOS_DEVELOP takes the place of the label in the boot sector, and BOOTDISK that of some boot
			// code: fsck.vfat notes both, and must find nothing else
			if in.FS == FAT32 {
				rest := regexp.MustCompile(`(?s)There are differences between boot sector and its backup\..*?Not automatically fixing this\.\n`).ReplaceAllString(mine, "")
				rest = regexp.MustCompile(`(?m)^.*(volume label in root directory|stored in boot sector and different|label from root directory to boot sector|label from boot sector)\.\n`).ReplaceAllString(rest, "")
				lines := strings.Split(strings.TrimSpace(rest), "\n")
				for _, l := range lines {
					l = strings.TrimSpace(l)
					if l != "" && l != "exit status 1" && l != "Leaving filesystem unchanged." && !strings.HasPrefix(l, "fsck.fat ") && !strings.HasPrefix(l, "IMG: ") {
						t.Errorf("fsck after the flags: %s", l)
					}
				}
			}
		})
	}
}

func TestDamaged(t *testing.T) {
	area := readArea(t, makeImage(t, images[2]))
	for _, c := range []struct {
		name string
		at   int
	}{{"main region", 200}, {"backup region", region + 200}, {"main checksum", 11*Sector + 7}, {"main checksum end", 12*Sector - 1}, {"backup checksum", 23 * Sector}} {
		bad := bytes.Clone(area)
		bad[c.at] ^= 1
		if _, err := Parse(bad); err != ErrChecksum {
			t.Errorf("%s: %v", c.name, err)
		}
		if _, err := Apply(bad, []Flag{Bootdisk}, nil); err != ErrChecksum {
			t.Errorf("%s: apply: %v", c.name, err)
		}
		if c.at%Sector != 7 && c.at != 12*Sector-1 { // the reference looks only at the first copy of the checksum
			if got, out, err := python(t, bad, "--bootdisk"); err == nil || !bytes.Equal(got, bad) {
				t.Errorf("%s: the reference wrote: %s", c.name, out)
			}
		}
	}
	// the bytes outside the checksum may change
	ok := bytes.Clone(area)
	ok[106], ok[112] = 2, 55
	if _, err := Parse(ok); err != nil {
		t.Errorf("volume flags: %v", err)
	}
	if _, err := Apply(area, []Flag{Script}, nil); err != ErrScriptExFAT {
		t.Errorf("SCRIPT on exFAT: %v", err)
	}
	if _, err := Apply(area, []Flag{"OTHER"}, nil); err != ErrFlag {
		t.Errorf("unknown flag: %v", err)
	}
}

func TestNotACard(t *testing.T) {
	fat := readArea(t, makeImage(t, images[0]))
	change := func(f func(b []byte)) []byte { b := bytes.Clone(fat); f(b); return b }
	for name, b := range map[string][]byte{
		"zeros":       make([]byte, AreaSize),
		"short":       fat[:512],
		"empty":       nil,
		"no 55AA":     change(func(b []byte) { b[510] = 0 }),
		"4K sectors":  change(func(b []byte) { b[11], b[12] = 0, 16 }),
		"no clusters": change(func(b []byte) { b[13] = 0 }),
		"3 clusters":  change(func(b []byte) { b[13] = 3 }),
		"root dir":    change(func(b []byte) { b[17] = 2 }),
		"no size":     change(func(b []byte) { copy(b[32:36], []byte{0, 0, 0, 0}) }),
		"FAT16":       change(func(b []byte) { copy(b[82:], "xxxxxxxx"); copy(b[54:], "FAT16   ") }),
		"NTFS":        change(func(b []byte) { copy(b[82:], "xxxxxxxx"); copy(b[3:], "NTFS    ") }),
	} {
		if _, err := Parse(b); err == nil {
			t.Errorf("%s accepted", name)
		}
		if _, err := Apply(b, []Flag{Bootdisk}, nil); err == nil {
			t.Errorf("%s written", name)
		}
	}
}

// A card pulled in the middle of writing must keep one whole exFAT region.
func TestOrder(t *testing.T) {
	area := readArea(t, makeImage(t, images[2]))
	after, err := Apply(area, []Flag{Bootdisk, EOSDevelop}, nil)
	if err != nil {
		t.Fatal(err)
	}
	now := bytes.Clone(area)
	list := Changed(area, after)
	if len(list) != 4 {
		t.Fatalf("sectors %v", list)
	}
	for _, s := range list {
		copy(now[s*Sector:], after[s*Sector:(s+1)*Sector])
		if checkExfatRegion(now[:region]) != nil && checkExfatRegion(now[region:]) != nil {
			t.Errorf("both regions are broken after sector %d", s)
		}
	}
	if !bytes.Equal(now, after) {
		t.Error("sectors missing")
	}
}
