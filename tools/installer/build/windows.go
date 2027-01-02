package main

import (
	"bytes"
	"encoding/binary"
	"strconv"
	"strings"
	"unicode/utf16"

	"mlinstaller/project"
)

const manifest = `<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">
<trustInfo xmlns="urn:schemas-microsoft-com:asm.v3"><security><requestedPrivileges><requestedExecutionLevel level="asInvoker" uiAccess="false"/></requestedPrivileges></security></trustInfo>
<compatibility xmlns="urn:schemas-microsoft-com:compatibility.v1"><application><supportedOS Id="{8e0f7a12-bfb3-4fe8-b9a5-48fd50a15a9a}"/></application></compatibility>
</assembly>
`

func wide(s string) []byte {
	var b []byte
	for _, u := range utf16.Encode([]rune(s + "\x00")) {
		b = binary.LittleEndian.AppendUint16(b, u)
	}
	return b
}

func pad4(b []byte) []byte {
	for len(b)%4 != 0 {
		b = append(b, 0)
	}
	return b
}

// versionBlock is one node of a VERSIONINFO resource.
func versionBlock(key string, text bool, value []byte, children ...[]byte) []byte {
	le := binary.LittleEndian
	b := make([]byte, 6)
	n := len(value)
	if text {
		le.PutUint16(b[4:], 1)
		n /= 2 // counted in characters
	}
	le.PutUint16(b[2:], uint16(n))
	b = pad4(append(b, wide(key)...))
	b = append(b, value...)
	for _, c := range children {
		b = append(pad4(b), c...)
	}
	le.PutUint16(b, uint16(len(b)))
	return b
}

func versionInfo(version string) []byte {
	var n [4]uint16
	for i, p := range strings.SplitN(strings.SplitN(version, "-", 2)[0], ".", 4) {
		v, _ := strconv.Atoi(p)
		n[i] = uint16(v)
	}
	ms, ls := uint32(n[0])<<16|uint32(n[1]), uint32(n[2])<<16|uint32(n[3])
	var fixed bytes.Buffer
	binary.Write(&fixed, binary.LittleEndian, []uint32{0xFEEF04BD, 0x10000, ms, ls, ms, ls, 0x3f, 0, 0x40004, 1, 0, 0, 0})
	str := func(k, v string) []byte { return versionBlock(k, true, wide(v)) }
	return versionBlock("VS_VERSION_INFO", false, fixed.Bytes(),
		versionBlock("StringFileInfo", true, nil, versionBlock("040904B0", true, nil,
			str("FileDescription", "Magic Lantern card installer (unofficial)"), str("ProductName", "Magic Lantern card installer (unofficial)"),
			str("FileVersion", version), str("ProductVersion", version), str("OriginalFilename", project.This.Asset("windows")),
			str("LegalCopyright", "GPL v2. A community project, not made by Canon."))),
		versionBlock("VarFileInfo", true, nil, versionBlock("Translation", false, []byte{0x09, 0x04, 0xB0, 0x04})))
}

// windowsResource makes an object file with the icon, the version and the manifest.
func windowsResource(version string) []byte {
	le := binary.LittleEndian
	type res struct {
		kind, id int
		data     []byte
	}
	var list []res
	group := []byte{0, 0, 1, 0, 4, 0}
	for i, size := range []int{16, 32, 48, 256} {
		data := pngIcon(size)
		if size < 256 {
			data = bmpIcon(size)
		}
		list = append(list, res{3, i + 1, data})
		group = append(group, byte(size), byte(size), 0, 0, 1, 0, 32, 0)
		group = le.AppendUint32(group, uint32(len(data)))
		group = le.AppendUint16(group, uint16(i+1))
	}
	list = append(list, res{14, 1, group}, res{16, 1, versionInfo(version)}, res{24, 1, []byte(manifest)})

	// three levels of directories: kind, number, language
	kinds := []int{3, 14, 16, 24}
	count := func(k int) (n int) {
		for _, r := range list {
			if r.kind == k {
				n++
			}
		}
		return n
	}
	dir := func(n int) []byte { b := make([]byte, 16); le.PutUint16(b[14:], uint16(n)); return b }
	entry := func(id, to int, sub bool) []byte {
		if sub {
			to |= 1 << 31
		}
		return le.AppendUint32(le.AppendUint32(nil, uint32(id)), uint32(to))
	}
	l1 := 16 + 8*len(kinds)
	l2 := 0
	for _, k := range kinds {
		l2 += 16 + 8*count(k)
	}
	l3 := 24 * len(list)
	leaves, blobs := l1+l2+l3, l1+l2+l3+16*len(list)
	var a, b, c, d, data []byte
	a = dir(len(kinds))
	at2, i := l1, 0
	var relocs []uint32
	for _, k := range kinds {
		n := count(k)
		a = append(a, entry(k, at2, true)...)
		b = append(b, dir(n)...)
		at2 += 16 + 8*n
		for _, r := range list {
			if r.kind != k {
				continue
			}
			b = append(b, entry(r.id, l1+l2+24*i, true)...)
			c = append(append(c, dir(1)...), entry(0x409, leaves+16*i, false)...)
			relocs = append(relocs, uint32(leaves+16*i))
			d = le.AppendUint32(d, uint32(blobs+len(data)))
			d = le.AppendUint32(d, uint32(len(r.data)))
			d = append(d, make([]byte, 8)...)
			data = append(data, r.data...)
			for len(data)%8 != 0 {
				data = append(data, 0)
			}
			i++
		}
	}
	section := bytes.Join([][]byte{a, b, c, d, data}, nil)

	const headers = 20 + 40
	var o bytes.Buffer
	w := func(v ...any) {
		for _, x := range v {
			binary.Write(&o, le, x)
		}
	}
	symbols := headers + len(section) + 10*len(relocs)
	w(uint16(0x8664), uint16(1), uint32(0), uint32(symbols), uint32(1), uint16(0), uint16(0))
	o.WriteString(".rsrc\x00\x00\x00")
	w(uint32(0), uint32(0), uint32(len(section)), uint32(headers), uint32(headers+len(section)), uint32(0), uint16(len(relocs)), uint16(0), uint32(0x40000040))
	o.Write(section)
	for _, r := range relocs {
		w(r, uint32(0), uint16(3)) // IMAGE_REL_AMD64_ADDR32NB
	}
	o.WriteString(".rsrc\x00\x00\x00")
	w(uint32(0), int16(1), uint16(0), uint8(3), uint8(0), uint32(4))
	return o.Bytes()
}
