package disk

import "testing"

func TestMounts(t *testing.T) {
	m := parseMounts(`36 35 98:0 /mnt1 /mnt2 rw,noatime master:1 - ext3 /dev/root rw,errors=continue
40 35 8:17 / /media/u/My\040card rw,nosuid shared:1 - vfat /dev/sdb1 rw,fmask=0022
broken line
`)
	if len(m) != 2 || m[1].point != "/media/u/My card" || m[1].dev != "8:17" || m[1].fs != "vfat" {
		t.Errorf("%+v", m)
	}
	for p, want := range map[string]bool{"/": true, "/boot/efi": true, "/home": true, "/media/u/x": false, "/mnt/card": false, "/bootcard": false} {
		if systemPlace(p) != want {
			t.Errorf("%s", p)
		}
	}
}

// The disks of the computer that runs the tests must never be offered.
func TestThisComputer(t *testing.T) {
	cards, err := List()
	if err != nil {
		t.Fatal(err)
	}
	for _, c := range cards {
		if c.Refuse() == "" && systemPlace(c.Mount) {
			t.Errorf("%+v", c)
		}
	}
}
