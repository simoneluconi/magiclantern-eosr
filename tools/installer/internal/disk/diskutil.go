package disk

import (
	"fmt"
	"strings"
)

const noSerial = "0000-"

// HasSerial: Serial changes when the card is formatted.
func (c Card) HasSerial() bool {
	return c.Serial != "" && (len(c.Serial) == 9 || !strings.HasPrefix(c.Serial, noSerial))
}

// cardFrom makes a Card of two answers of "diskutil info -plist", for the whole disk and for one partition.
// Only used on a Mac, but tested everywhere.
func cardFrom(whole, part map[string]any) Card {
	str := func(k string) string { s, _ := part[k].(string); return s }
	num := func(m map[string]any, k string) int64 { n, _ := m[k].(int64); return n }
	yes := func(m map[string]any, k string) bool { b, _ := m[k].(bool); return b }
	c := Card{
		Device: "/dev/" + str("DeviceIdentifier"), Disk: "/dev/" + str("ParentWholeDisk"),
		Label: str("VolumeName"), Serial: str("VolumeUUID"), Mount: str("MountPoint"),
		Size: num(part, "Size"), DiskSize: num(whole, "Size"), Offset: num(part, "PartitionMapPartitionOffset"),
		Removable: yes(whole, "RemovableMedia") && whole["VirtualOrPhysical"] != "Virtual" && whole["BusProtocol"] != "Disk Image",
	}
	if c.Size == 0 {
		c.Size = num(part, "TotalSize")
	}
	if c.DiskSize == 0 {
		c.DiskSize = num(whole, "TotalSize")
	}
	if c.Serial == "" {
		// without the UUID a card is still told apart by its sizes; not enough to remember it (see HasSerial)
		c.Serial = fmt.Sprintf("%s%x-%x", noSerial, c.DiskSize, c.Size)
	}
	if c.Offset == 0 && c.Device != c.Disk {
		c.Offset = 1 // it is a partition, whatever the key is called on this version of macOS
	}
	if w, ok := whole["WritableMedia"].(bool); ok && !w {
		c.Locked = true
	}
	if w, ok := part["WritableVolume"].(bool); ok && !w && c.Mount != "" {
		c.Locked = true
	}
	names := str("FilesystemName") + " " + str("FilesystemUserVisibleName") + " " + str("FilesystemType") + " " + str("Content")
	switch low := strings.ToLower(names); {
	case strings.Contains(low, "exfat"):
		c.FS = "exFAT"
	case strings.Contains(low, "fat32") || strings.Contains(low, "fat_32"):
		c.FS = "FAT32"
	default:
		c.FS = str("FilesystemType")
	}
	return c
}
