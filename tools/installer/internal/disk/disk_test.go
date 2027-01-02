package disk

import (
	"reflect"
	"testing"
)

const infoDisk = `<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
	<key>BusProtocol</key><string>Secure Digital</string>
	<key>DeviceIdentifier</key><string>disk4</string>
	<key>RemovableMedia</key><true/>
	<key>Size</key><integer>15931539456</integer>
	<key>VirtualOrPhysical</key><string>Physical</string>
	<key>WritableMedia</key><true/>
	<key>SMARTDeviceSpecificKeysMayVaryNotGuaranteed</key><dict/>
	<key>List</key><array><integer>1</integer><string>a &amp; b</string><dict><key>x</key><false/></dict></array>
</dict></plist>`

const infoPart = `<plist version="1.0"><dict>
	<key>DeviceIdentifier</key><string>disk4s1</string>
	<key>ParentWholeDisk</key><string>disk4</string>
	<key>FilesystemName</key><string>MS-DOS FAT32</string>
	<key>FilesystemType</key><string>msdos</string>
	<key>MountPoint</key><string>/Volumes/EOS_DIGITAL</string>
	<key>PartitionMapPartitionOffset</key><integer>4194304</integer>
	<key>Size</key><integer>15927345152</integer>
	<key>VolumeName</key><string>EOS_DIGITAL</string>
	<key>VolumeUUID</key><string>9A3F8A3E-7F4B-3B5C-8B0E-0123456789AB</string>
	<key>WritableVolume</key><true/>
</dict></plist>`

func plist(t *testing.T, s string) map[string]any {
	t.Helper()
	v, err := parsePlist([]byte(s))
	if err != nil {
		t.Fatal(err)
	}
	return v.(map[string]any)
}

func TestMacCard(t *testing.T) {
	w, p := plist(t, infoDisk), plist(t, infoPart)
	if !reflect.DeepEqual(w["List"], []any{int64(1), "a & b", map[string]any{"x": false}}) {
		t.Errorf("array: %v", w["List"])
	}
	c := cardFrom(w, p)
	want := Card{Device: "/dev/disk4s1", Disk: "/dev/disk4", Label: "EOS_DIGITAL", FS: "FAT32", Serial: "9A3F8A3E-7F4B-3B5C-8B0E-0123456789AB",
		Size: 15927345152, DiskSize: 15931539456, Offset: 4194304, Mount: "/Volumes/EOS_DIGITAL", Removable: true}
	if c != want || c.RefuseUnlock() != "" {
		t.Errorf("%+v %s", c, c.RefuseUnlock())
	}
	delete(p, "VolumeUUID")
	if c := cardFrom(w, p); c.HasSerial() || c.Refuse() != "" || !want.HasSerial() {
		t.Errorf("without UUID: %+v", c)
	}
	w["VirtualOrPhysical"] = "Virtual"
	if cardFrom(w, p).Refuse() != NotRemovable {
		t.Error("disk image accepted")
	}
	w["VirtualOrPhysical"], w["RemovableMedia"] = "Physical", false
	if cardFrom(w, p).Refuse() != NotRemovable {
		t.Error("external hard disk accepted")
	}
	w["RemovableMedia"], w["WritableMedia"] = true, false
	if cardFrom(w, p).Refuse() != LockedCard {
		t.Error("write protection not seen")
	}
	for _, bad := range []string{"", "<plist>", "<plist><dict><key>a</key></dict></plist>", "x", "<plist></plist>"} {
		if _, err := parsePlist([]byte(bad)); err == nil {
			t.Errorf("%q accepted", bad)
		}
	}
}

func TestRefuse(t *testing.T) {
	good := Card{Device: "E:", FS: "exFAT", Serial: "1234-ABCD", Size: 255 << 30, DiskSize: 256 << 30, Offset: 1 << 20, Removable: true}
	if r := good.Refuse(); r != "" {
		t.Fatal(r)
	}
	if r := good.RefuseUnlock(); r != TooBig {
		t.Error(r)
	}
	small := good
	small.Size, small.DiskSize = 15<<30, 16<<30
	if r := small.RefuseUnlock(); r != UnlockFS {
		t.Error(r)
	}
	other := good
	other.Serial = "1234-ABCE"
	if other.ID() == good.ID() || other.SameAs(good) {
		t.Error("formatted card taken for the same")
	}
	moved := good
	moved.Device = "F:"
	if moved.ID() == good.ID() || !moved.SameAs(good) {
		t.Error("same card under another name")
	}
}
