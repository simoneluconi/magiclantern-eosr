// Package mlfiles knows the files of Magic Lantern for the R6: how to tell a whole autoexec.bin from a broken one,
// which release it is, and what a release zip must look like.
package mlfiles

import (
	"bytes"
	_ "embed"
	"encoding/binary"
	"encoding/json"
	"regexp"
	"strings"
)

// Autoexec is what an autoexec.bin says about itself.
type Autoexec struct {
	Whole  bool   // complete, and made for the R6 with firmware 1.9.0
	Commit string // "5367574b6"
	Built  string // "2027-01-01"
}

var (
	autoexecHead = []byte{0x00, 0xbf, 0x01, 0xe0}
	reCommit     = regexp.MustCompile(`\nCommit: ([0-9a-f]{7,40})`)
	reBuilt      = regexp.MustCompile(`\nBuilt on : (\d{4}-\d\d-\d\d)`)
)

// ReadAutoexec checks an autoexec.bin. The build adds a last word that makes the XOR of the whole file zero
// (build_tools/xor_chk.c), and the text with camera, firmware and commit is near the start.
func ReadAutoexec(b []byte) Autoexec {
	var a Autoexec
	head := b[:min(len(b), 1024)]
	if m := reCommit.FindSubmatch(head); m != nil {
		a.Commit = string(m[1])
	}
	if m := reBuilt.FindSubmatch(head); m != nil {
		a.Built = string(m[1])
	}
	if len(b) < 64<<10 || len(b)%4 != 0 || !bytes.HasPrefix(b, autoexecHead) ||
		!bytes.Contains(head, []byte("\nCamera   : R6\n")) || !bytes.Contains(head, []byte("\nFirmware : 190\n")) {
		return a
	}
	var x uint32
	for i := 0; i < len(b); i += 4 {
		x ^= binary.LittleEndian.Uint32(b[i:])
	}
	a.Whole = x == 0
	return a
}

//go:embed versions.json
var versionsJSON []byte

// versions: first 9 digits of the commit -> release, for the releases published before this program was built
var versions = func() map[string]string {
	m := map[string]string{}
	if err := json.Unmarshal(versionsJSON, &m); err != nil {
		panic(err)
	}
	return m
}()

// VersionOf names the release built from this commit, or "". more holds releases learned from GitHub.
func VersionOf(commit string, more map[string]string) string {
	if len(commit) < 7 {
		return ""
	}
	for _, m := range []map[string]string{more, versions} {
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

// module names this project has shipped: only these may be removed from ML/modules by an update
//
//go:embed modules.txt
var modulesTXT string

var ourModules = func() map[string]bool {
	m := map[string]bool{}
	for _, f := range strings.Fields(modulesTXT) {
		m[strings.ToLower(f)] = true
	}
	return m
}()

// OursInModules: is this file name in ML/modules one that this project has shipped at some time?
func OursInModules(name string) bool {
	base, ext, _ := strings.Cut(strings.ToLower(name), ".")
	return (ext == "mo" || ext == "hid") && ourModules[base] || base == "r6_190" && ext == "sym"
}
