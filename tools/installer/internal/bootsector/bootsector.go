// Package bootsector reads and changes the text markings ("flags") that Canon cameras look for in the
// first sectors of a card. It only works on bytes in memory: no disk access here.
//
// Offsets and checksum as in tools/card-flags/edit_card_flags.py; the tests compare the two byte for byte.
package bootsector

import (
	"bytes"
	"encoding/binary"
	"errors"
)

const (
	Sector   = 512
	region   = 12 * Sector // one exFAT boot region
	AreaSize = 2 * region  // exFAT main + backup region: the most we ever read or write
)

// FS is a file system we can work on.
type FS string

const (
	FAT32 FS = "FAT32"
	ExFAT FS = "exFAT"
)

// Flag is one marking.
type Flag string

const (
	Script     Flag = "SCRIPT"
	Bootdisk   Flag = "BOOTDISK"
	EOSDevelop Flag = "EOS_DEVELOP"
)

// AllFlags in a fixed order.
var AllFlags = []Flag{Script, Bootdisk, EOSDevelop}

var offsets = map[FS]map[Flag]int{
	FAT32: {EOSDevelop: 71, Bootdisk: 92, Script: 496},
	// SCRIPT is not possible on exFAT: Canon's code looks for it where it would break the file system
	ExFAT: {EOSDevelop: 130, Bootdisk: 122},
}

var (
	ErrUnsupported = errors.New("not a FAT32 or exFAT boot sector")
	ErrChecksum    = errors.New("exFAT boot region with a bad checksum")
	ErrScriptExFAT = errors.New("SCRIPT needs a FAT32 card")
	ErrFlag        = errors.New("unknown flag")
)

// Info is what the boot sectors say.
type Info struct {
	FS     FS
	Serial uint32
	Bytes  int64 // size of the volume
	Flags  map[Flag]bool
}

func exfatChecksum(r []byte) uint32 {
	var c uint32
	for i := 0; i < 11*Sector; i++ {
		// VolumeFlags and PercentInUse change all the time: not part of the checksum
		if i == 106 || i == 107 || i == 112 {
			continue
		}
		c = (c<<31 | c>>1) + uint32(r[i])
	}
	return c
}

func checkExfatRegion(r []byte) error {
	if !bytes.Equal(r[3:11], []byte("EXFAT   ")) || r[510] != 0x55 || r[511] != 0xAA || r[108] != 9 {
		return ErrUnsupported
	}
	want := exfatChecksum(r)
	for i := 11 * Sector; i < 12*Sector; i += 4 {
		if binary.LittleEndian.Uint32(r[i:]) != want {
			return ErrChecksum
		}
	}
	return nil
}

func detect(area []byte) (FS, error) {
	if len(area) != AreaSize {
		return "", ErrUnsupported
	}
	if bytes.Equal(area[3:11], []byte("EXFAT   ")) {
		for base := 0; base < AreaSize; base += region {
			if err := checkExfatRegion(area[base : base+region]); err != nil {
				return "", err
			}
		}
		return ExFAT, nil
	}
	if bytes.Equal(area[82:90], []byte("FAT32   ")) {
		perCluster := area[13]
		if area[510] != 0x55 || area[511] != 0xAA ||
			binary.LittleEndian.Uint16(area[11:]) != Sector || // bytes per sector
			perCluster == 0 || perCluster&(perCluster-1) != 0 ||
			area[16] < 1 || area[16] > 2 || // number of FATs
			binary.LittleEndian.Uint16(area[17:]) != 0 || // root entries: 0 on FAT32
			binary.LittleEndian.Uint32(area[32:]) == 0 {
			return "", ErrUnsupported
		}
		return FAT32, nil
	}
	return "", ErrUnsupported
}

// Parse reads the first AreaSize bytes of a volume. It fails on anything that isn't a sound FAT32 or exFAT start.
func Parse(area []byte) (Info, error) {
	fs, err := detect(area)
	if err != nil {
		return Info{}, err
	}
	in := Info{FS: fs, Flags: map[Flag]bool{}}
	bases := []int{0}
	if fs == ExFAT {
		in.Serial = binary.LittleEndian.Uint32(area[100:])
		in.Bytes = int64(binary.LittleEndian.Uint64(area[72:])) * Sector
		bases = append(bases, region)
	} else {
		in.Serial = binary.LittleEndian.Uint32(area[67:])
		in.Bytes = int64(binary.LittleEndian.Uint32(area[32:])) * Sector
	}
	for f, off := range offsets[fs] {
		has := true
		for _, b := range bases {
			has = has && bytes.Equal(area[b+off:b+off+len(f)], []byte(f))
		}
		in.Flags[f] = has
	}
	return in, nil
}

// Apply returns a copy of area with the flags in set written and the ones in clear removed.
// A flag to clear that isn't there is left alone: the bytes in its place belong to something else.
func Apply(area []byte, set, clear []Flag) ([]byte, error) {
	fs, err := detect(area)
	if err != nil {
		return nil, err
	}
	for _, f := range append(append([]Flag{}, set...), clear...) {
		if f != Script && f != Bootdisk && f != EOSDevelop {
			return nil, ErrFlag
		}
	}
	out := bytes.Clone(area)
	bases := []int{0}
	if fs == ExFAT {
		bases = append(bases, region)
	}
	for _, b := range bases {
		for _, f := range clear {
			off, ok := offsets[fs][f]
			if ok && bytes.Equal(out[b+off:b+off+len(f)], []byte(f)) {
				copy(out[b+off:], make([]byte, len(f)))
			}
		}
		for _, f := range set {
			off, ok := offsets[fs][f]
			if !ok {
				return nil, ErrScriptExFAT
			}
			copy(out[b+off:], f)
		}
		if fs == ExFAT {
			c := exfatChecksum(out[b : b+region])
			for i := b + 11*Sector; i < b+12*Sector; i += 4 {
				binary.LittleEndian.PutUint32(out[i:], c)
			}
		}
	}
	return out, nil
}

// Changed lists the sectors that differ, in the order they must be written: the backup region of exFAT first,
// so that one of the two regions is always whole if the card is pulled in the middle.
func Changed(before, after []byte) []int {
	var list []int
	add := func(from, to int) {
		for s := from; s < to; s++ {
			if !bytes.Equal(before[s*Sector:(s+1)*Sector], after[s*Sector:(s+1)*Sector]) {
				list = append(list, s)
			}
		}
	}
	add(12, 24)
	add(0, 12)
	return list
}
