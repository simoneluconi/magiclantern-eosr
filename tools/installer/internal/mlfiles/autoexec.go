// Package mlfiles knows the files of Magic Lantern: how to tell a whole autoexec.bin from a broken one, for which
// camera and which release it is, and what a release zip must look like.
package mlfiles

import (
	"bytes"
	"encoding/binary"
	"regexp"
	"strings"

	"mlinstaller/cameras"
)

// Autoexec is what an autoexec.bin says about itself.
type Autoexec struct {
	Whole  bool          // complete, and made for a camera and firmware we know: Port
	Port   *cameras.Port // also if it isn't whole, as long as its text can be read
	Commit string        // "5367574b6"
	Built  string        // "2027-01-01"
}

var (
	reCamera   = regexp.MustCompile(`\nCamera   : ([0-9A-Za-z]+)`)
	reFirmware = regexp.MustCompile(`\nFirmware : ([0-9A-Za-z]+)`)
	reCommit   = regexp.MustCompile(`\nCommit: ([0-9a-f]{7,40})`)
	reBuilt    = regexp.MustCompile(`\nBuilt on : (\d{4}-\d\d-\d\d)`)
)

func first(re *regexp.Regexp, b []byte) string {
	if m := re.FindSubmatch(b); m != nil {
		return string(m[1])
	}
	return ""
}

// ReadAutoexec checks an autoexec.bin. The text with camera, firmware and commit is near the start. Where the build
// adds a last word that makes the XOR of the whole file zero (build_tools/xor_chk.c), every damage is found.
func ReadAutoexec(b []byte) Autoexec {
	head := b[:min(len(b), 1024)]
	a := Autoexec{Commit: first(reCommit, head), Built: first(reBuilt, head)}
	camera, firmware := first(reCamera, head), first(reFirmware, head)
	for _, p := range cameras.All {
		if p.Autoexec.Camera == camera && p.Autoexec.Firmware == firmware {
			a.Port = p
		}
	}
	if a.Port == nil || len(b) < 64<<10 || len(b)%4 != 0 || !bytes.HasPrefix(b, a.Port.StartBytes()) {
		return a
	}
	var x uint32
	for i := 0; i < len(b) && a.Port.Autoexec.XOR; i += 4 {
		x ^= binary.LittleEndian.Uint32(b[i:])
	}
	a.Whole = x == 0
	return a
}

// OtherCamera tells if this autoexec.bin is Magic Lantern for something that this program doesn't know.
func OtherCamera(b []byte) bool {
	return ReadAutoexec(b).Port == nil && (first(reCamera, b) != "" || first(reFirmware, b) != "")
}

// VersionOf names the release built from this commit, or "". more holds releases learned from GitHub.
func VersionOf(p *cameras.Port, commit string, more map[string]string) string {
	if p == nil || len(commit) < 7 {
		return ""
	}
	for _, m := range []map[string]string{more, p.Versions} {
		for c, v := range m {
			if strings.HasPrefix(c, commit) || strings.HasPrefix(commit, c) {
				return v
			}
		}
	}
	return ""
}

// Published tells if the build from this commit is the one published as this version. Another project can have a
// version with the same number. Without the list from GitHub (more) the number has to be enough.
func Published(commit, version string, more map[string]string) bool {
	for c, v := range more {
		if v == version {
			return commit != "" && (strings.HasPrefix(c, commit) || strings.HasPrefix(commit, c))
		}
	}
	return true
}
