// Package mltest makes small stand-ins for the tests: an autoexec.bin that passes the checks, a release zip, and
// the first sectors of a card. Nothing here is part of the program.
package mltest

import (
	"archive/zip"
	"bytes"
	"encoding/binary"
	"fmt"
	"math/rand"
	"sort"
)

// Autoexec makes a file with the header, the text and the checksum of a real autoexec.bin.
func Autoexec(commit string, seed int64) []byte {
	b := make([]byte, 80<<10)
	rand.New(rand.NewSource(seed)).Read(b)
	copy(b, []byte{0x00, 0xbf, 0x01, 0xe0})
	copy(b[64:], fmt.Sprintf("\n\nMagic Lantern 2027-01-01.R6.190\nCamera   : R6\nFirmware : 190\nCommit: %s r6.190-clean\nBuilt on : 2027-01-01 15:48:56 by x@y\n\n\x00", commit))
	var x uint32
	for i := 0; i < len(b)-4; i += 4 {
		x ^= binary.LittleEndian.Uint32(b[i:])
	}
	binary.LittleEndian.PutUint32(b[len(b)-4:], x)
	return b
}

// Files of a small release.
func Files(commit string, seed int64) map[string][]byte {
	data := func(n int) []byte { b := make([]byte, n); rand.New(rand.NewSource(seed + int64(n))).Read(b); return b }
	return map[string][]byte{
		"autoexec.bin": Autoexec(commit, seed), "ML/modules/R6_190.sym": data(3000), "ML/modules/lua.mo": data(70000),
		"ML/modules/silent.hid": {}, "ML/fonts/term12.rbf": data(1780), "ML/scripts/calc.lua": data(512),
		"ML/scripts/lib/keys.lua": data(4097), "ML/cropmks/CineSco2.bmp": data(7420), "ML/README": data(10),
	}
}

// Zip packs files.
func Zip(files map[string][]byte) []byte {
	var out bytes.Buffer
	z := zip.NewWriter(&out)
	var names []string
	for n := range files {
		names = append(names, n)
	}
	sort.Strings(names)
	for _, n := range names {
		w, _ := z.Create(n)
		w.Write(files[n])
	}
	z.Close()
	return out.Bytes()
}

// BootArea makes the first sectors of a FAT32 or exFAT volume.
func BootArea(fs string, serial uint32, size int64) []byte {
	b := make([]byte, 24*512)
	le := binary.LittleEndian
	if fs == "FAT32" {
		copy(b, []byte{0xeb, 0x58, 0x90})
		copy(b[3:], "MSDOS5.0")
		le.PutUint16(b[11:], 512)
		b[13], b[16] = 64, 2
		le.PutUint32(b[32:], uint32(size/512))
		le.PutUint32(b[67:], serial)
		copy(b[71:], "EOS_DIGITAL")
		copy(b[82:], "FAT32   ")
		b[510], b[511] = 0x55, 0xAA
		return b
	}
	r := b[:12*512]
	copy(r, []byte{0xeb, 0x76, 0x90})
	copy(r[3:], "EXFAT   ")
	le.PutUint64(r[72:], uint64(size/512))
	le.PutUint32(r[100:], serial)
	r[108], r[109], r[110] = 9, 8, 1
	r[510], r[511] = 0x55, 0xAA
	var c uint32
	for i := 0; i < 11*512; i++ {
		if i != 106 && i != 107 && i != 112 {
			c = (c<<31 | c>>1) + uint32(r[i])
		}
	}
	for i := 11 * 512; i < 12*512; i += 4 {
		le.PutUint32(r[i:], c)
	}
	copy(b[12*512:], r)
	return b
}
