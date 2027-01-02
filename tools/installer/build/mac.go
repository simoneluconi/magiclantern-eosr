package main

import (
	"bytes"
	"crypto/sha1"
	"crypto/sha256"
	"encoding/base64"
	"encoding/binary"
	"errors"
	"fmt"
	"io/fs"
	"strings"
)

// The Mac app: one program for Intel and Apple silicon in a bundle, signed "ad hoc" (without a developer
// account). Apple silicon runs nothing unsigned, and a downloaded bundle whose signature doesn't cover its own
// files is called "damaged"; codesign does this on a Mac, here it's done on any system.

type appFile struct {
	name string
	mode fs.FileMode
	data []byte
}

const executable = "installer"

func infoPlist(version string) []byte {
	return []byte(`<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleDevelopmentRegion</key><string>en</string>
	<key>CFBundleDisplayName</key><string>` + appName + `</string>
	<key>CFBundleExecutable</key><string>` + executable + `</string>
	<key>CFBundleIconFile</key><string>icon</string>
	<key>CFBundleIdentifier</key><string>` + bundle + `</string>
	<key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
	<key>CFBundleName</key><string>` + appName + `</string>
	<key>CFBundlePackageType</key><string>APPL</string>
	<key>CFBundleShortVersionString</key><string>` + version + `</string>
	<key>CFBundleVersion</key><string>` + version + `</string>
	<key>LSMinimumSystemVersion</key><string>13.0</string>
	<key>LSUIElement</key><true/>
	<key>NSRemovableVolumesUsageDescription</key><string>To copy Magic Lantern to your camera's memory card.</string>
</dict>
</plist>
`)
}

func codeResources(files []appFile) []byte {
	var f1, f2 strings.Builder
	for _, f := range files {
		name := strings.TrimPrefix(f.name, "Contents/")
		s1, s2 := sha1.Sum(f.data), sha256.Sum256(f.data)
		fmt.Fprintf(&f1, "\t\t<key>%s</key>\n\t\t<data>%s</data>\n", name, base64.StdEncoding.EncodeToString(s1[:]))
		fmt.Fprintf(&f2, "\t\t<key>%s</key>\n\t\t<dict>\n\t\t\t<key>hash2</key>\n\t\t\t<data>%s</data>\n\t\t</dict>\n", name, base64.StdEncoding.EncodeToString(s2[:]))
	}
	// the rules that codesign itself writes
	return []byte(`<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>files</key>
	<dict>
` + f1.String() + `	</dict>
	<key>files2</key>
	<dict>
` + f2.String() + `	</dict>
	<key>rules</key>
	<dict>
		<key>^Resources/</key><true/>
		<key>^Resources/.*\.lproj/</key><dict><key>optional</key><true/><key>weight</key><real>1000</real></dict>
		<key>^Resources/.*\.lproj/locversion.plist$</key><dict><key>omit</key><true/><key>weight</key><real>1100</real></dict>
		<key>^Resources/Base\.lproj/</key><dict><key>weight</key><real>1010</real></dict>
		<key>^version.plist$</key><true/>
	</dict>
	<key>rules2</key>
	<dict>
		<key>.*\.dSYM($|/)</key><dict><key>weight</key><real>11</real></dict>
		<key>^(.*/)?\.DS_Store$</key><dict><key>omit</key><true/><key>weight</key><real>2000</real></dict>
		<key>^(Frameworks|SharedFrameworks|PlugIns|Plug-ins|XPCServices|Helpers|MacOS|Library/(Automator|Spotlight|LoginItems))/</key><dict><key>nested</key><true/><key>weight</key><real>10</real></dict>
		<key>^.*</key><true/>
		<key>^Info\.plist$</key><dict><key>omit</key><true/><key>weight</key><real>20</real></dict>
		<key>^PkgInfo$</key><dict><key>omit</key><true/><key>weight</key><real>20</real></dict>
		<key>^Resources/</key><dict><key>weight</key><real>20</real></dict>
		<key>^Resources/.*\.lproj/</key><dict><key>optional</key><true/><key>weight</key><real>1000</real></dict>
		<key>^Resources/.*\.lproj/locversion.plist$</key><dict><key>omit</key><true/><key>weight</key><real>1100</real></dict>
		<key>^Resources/Base\.lproj/</key><dict><key>weight</key><real>1010</real></dict>
		<key>^[^/]+$</key><dict><key>nested</key><true/><key>weight</key><real>10</real></dict>
		<key>^embedded\.provisionprofile$</key><dict><key>weight</key><real>20</real></dict>
		<key>^version\.plist$</key><dict><key>weight</key><real>20</real></dict>
	</dict>
</dict>
</plist>
`)
}

func macApp(intel, arm []byte, version string) ([]appFile, error) {
	info := infoPlist(version)
	resources := []appFile{{"Contents/Resources/icon.icns", 0o644, icns()}}
	seal := codeResources(resources)
	a, err := sign(intel, bundle, info, seal)
	if err != nil {
		return nil, err
	}
	b, err := sign(arm, bundle, info, seal)
	if err != nil {
		return nil, err
	}
	return append([]appFile{
		{"Contents/Info.plist", 0o644, info},
		{"Contents/MacOS/" + executable, 0o755, universal(a, b)},
		{"Contents/_CodeSignature/CodeResources", 0o644, seal},
	}, resources...), nil
}

// universal joins the two programs in one file, as lipo does.
func universal(intel, arm []byte) []byte {
	const align = 1 << 14
	up := func(n int) int { return (n + align - 1) &^ (align - 1) }
	at1 := align
	at2 := up(at1 + len(intel))
	out := make([]byte, at2+len(arm))
	be := binary.BigEndian
	head := []uint32{0xcafebabe, 2, 0x01000007, 3, uint32(at1), uint32(len(intel)), 14, 0x0100000c, 0, uint32(at2), uint32(len(arm)), 14}
	for i, v := range head {
		be.PutUint32(out[4*i:], v)
	}
	copy(out[at1:], intel)
	copy(out[at2:], arm)
	return out
}

const pageSize = 4096

// signature makes the signature for a program of which code is everything before the signature. info and seal may
// be nil: then it's the plain signature that Go's own linker makes for Apple silicon.
func signature(code []byte, id string, info, seal []byte, textOff, textSize uint64) []byte {
	be := binary.BigEndian
	var requirements []byte
	var special [][]byte // from the last to the first
	hash := func(b []byte) []byte { s := sha256.Sum256(b); return s[:] }
	if seal != nil {
		requirements = be.AppendUint32(be.AppendUint32(be.AppendUint32(nil, 0xfade0c01), 12), 0)
		special = [][]byte{hash(seal), hash(requirements), hash(info)}
	}
	pages := (len(code) + pageSize - 1) / pageSize
	const header = 88
	identOff := header
	hashOff := identOff + len(id) + 1 + 32*len(special)
	length := hashOff + 32*pages
	var d bytes.Buffer
	w := func(v ...any) {
		for _, x := range v {
			binary.Write(&d, be, x)
		}
	}
	w(uint32(0xfade0c02), uint32(length), uint32(0x20400), uint32(2), // ad hoc
		uint32(hashOff), uint32(identOff), uint32(len(special)), uint32(pages), uint32(len(code)),
		uint8(32), uint8(2), uint8(0), uint8(12), uint32(0), uint32(0), uint32(0), uint32(0), uint64(0),
		textOff, textSize, uint64(1)) // the main program
	d.WriteString(id + "\x00")
	for _, h := range special {
		d.Write(h)
	}
	for i := 0; i < len(code); i += pageSize {
		d.Write(hash(code[i:min(i+pageSize, len(code))]))
	}

	type blob struct {
		slot uint32
		data []byte
	}
	blobs := []blob{{0, d.Bytes()}}
	if seal != nil {
		blobs = append(blobs, blob{2, requirements}, blob{0x10000, be.AppendUint32(be.AppendUint32(nil, 0xfade0b01), 8)})
	}
	at := 12 + 8*len(blobs)
	var index, body []byte
	for _, b := range blobs {
		index = be.AppendUint32(be.AppendUint32(index, b.slot), uint32(at+len(body)))
		body = append(body, b.data...)
	}
	out := be.AppendUint32(nil, 0xfade0cc0)
	out = be.AppendUint32(out, uint32(at+len(body)))
	out = be.AppendUint32(out, uint32(len(blobs)))
	return append(append(out, index...), body...)
}

// sign puts a new signature in a 64 bit program for the Mac, in place of the linker's if there is one.
func sign(prog []byte, id string, info, seal []byte) ([]byte, error) {
	le := binary.LittleEndian
	if len(prog) < 32 || le.Uint32(prog) != 0xfeedfacf {
		return nil, errors.New("not a 64 bit Mac program")
	}
	b := bytes.Clone(prog)
	n, size := int(le.Uint32(b[16:])), int(le.Uint32(b[20:]))
	sig, linkedit := -1, -1
	var textOff, textSize uint64
	first := len(b)
	for i, at := 0, 32; i < n; i++ {
		switch le.Uint32(b[at:]) {
		case 0x1d: // LC_CODE_SIGNATURE
			sig = at
		case 0x19: // LC_SEGMENT_64
			switch string(bytes.TrimRight(b[at+8:at+24], "\x00")) {
			case "__LINKEDIT":
				linkedit = at
			case "__TEXT":
				textOff, textSize = le.Uint64(b[at+40:]), le.Uint64(b[at+48:])
				for s := range int(le.Uint32(b[at+64:])) {
					if off := int(le.Uint32(b[at+72+80*s+48:])); off > 0 {
						first = min(first, off)
					}
				}
			}
		}
		at += int(le.Uint32(b[at+4:]))
	}
	if linkedit < 0 || textSize == 0 {
		return nil, errors.New("unexpected layout")
	}
	linkOff := int(le.Uint64(b[linkedit+40:]))
	end := linkOff + int(le.Uint64(b[linkedit+48:]))
	if sig >= 0 {
		end = int(le.Uint32(b[sig+8:]))
	} else {
		if sig = 32 + size; sig+16 > first {
			return nil, errors.New("no room for the signature command")
		}
		if end != len(b) {
			return nil, errors.New("data after the last segment")
		}
		le.PutUint32(b[16:], uint32(n+1))
		le.PutUint32(b[20:], uint32(size+16))
		le.PutUint32(b[sig:], 0x1d)
		le.PutUint32(b[sig+4:], 16)
	}
	b = b[:end]
	for len(b)%16 != 0 {
		b = append(b, 0)
	}
	length := len(signature(b, id, info, seal, textOff, textSize))
	le.PutUint32(b[sig+8:], uint32(len(b)))
	le.PutUint32(b[sig+12:], uint32(length))
	fileSize := uint64(len(b) + length - linkOff)
	le.PutUint64(b[linkedit+48:], fileSize)
	le.PutUint64(b[linkedit+32:], fileSize) // the size in memory: not rounded, as Go's linker writes it
	return append(b, signature(b, id, info, seal, textOff, textSize)...), nil
}
