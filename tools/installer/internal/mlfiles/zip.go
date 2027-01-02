package mlfiles

import (
	"archive/zip"
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"io"
	"path"
	"sort"
	"strings"

	"mlinstaller/cameras"
)

const (
	AutoexecName = "autoexec.bin"
	MaxZip       = 64 << 20
	maxUnpacked  = 128 << 20
	maxFiles     = 4000
)

// File is one file of a release.
type File struct {
	Name   string // with forward slashes, from the top of the card
	Data   []byte
	SHA256 string
}

// Package is a whole release, checked.
type Package struct {
	Files    []File
	Version  string // "0.6.3", or "" if the release can't be told
	Autoexec Autoexec
	Port     *cameras.Port
}

var (
	ErrNotZip     = errors.New("not a zip, or a damaged one")
	ErrNotRelease = errors.New("not a Magic Lantern zip for a camera we know")
)

// Get returns a file of the package, or nil.
func (p *Package) Get(name string) *File {
	for i := range p.Files {
		if strings.EqualFold(p.Files[i].Name, name) {
			return &p.Files[i]
		}
	}
	return nil
}

// safeName accepts only plain names that exist as they are on FAT and can't leave the card.
func safeName(n string) bool {
	if n == "" || len(n) > 200 || path.Clean(n) != n || strings.HasPrefix(n, "/") {
		return false
	}
	for _, part := range strings.Split(n, "/") {
		if part == "" || strings.Trim(part, ". ") != part {
			return false // "..", ".", and names Windows would change
		}
		for _, r := range part {
			if r < 0x20 || r > 0x7e || strings.ContainsRune(`\:*?"<>|`, r) {
				return false
			}
		}
	}
	return true
}

// OpenPackage reads a release zip into memory (about 3 MB) and checks it: every file against its own CRC, only
// names that belong on the card, a whole autoexec.bin for a camera we know, and its symbol file.
func OpenPackage(data []byte, more map[string]string) (*Package, error) {
	z, err := zip.NewReader(bytes.NewReader(data), int64(len(data)))
	if err != nil {
		return nil, ErrNotZip
	}
	if len(z.File) > maxFiles {
		return nil, ErrNotRelease
	}
	p := &Package{}
	seen := map[string]bool{}
	total := 0
	for _, f := range z.File {
		if strings.HasSuffix(f.Name, "/") {
			continue
		}
		if !safeName(f.Name) || !f.Mode().IsRegular() {
			return nil, ErrNotRelease
		}
		if f.Name != AutoexecName && !strings.HasPrefix(f.Name, "ML/") {
			continue // nothing else belongs on the card
		}
		low := strings.ToLower(f.Name)
		if seen[low] {
			return nil, ErrNotRelease
		}
		seen[low] = true
		r, err := f.Open()
		if err != nil {
			return nil, ErrNotZip
		}
		b, err := io.ReadAll(io.LimitReader(r, int64(maxUnpacked-total)+1)) // the CRC is checked at the end
		r.Close()
		if err != nil {
			return nil, ErrNotZip
		}
		if total += len(b); total > maxUnpacked {
			return nil, ErrNotRelease
		}
		sum := sha256.Sum256(b)
		p.Files = append(p.Files, File{f.Name, b, hex.EncodeToString(sum[:])})
	}
	a := p.Get(AutoexecName)
	if a == nil {
		return nil, ErrNotRelease
	}
	if p.Autoexec = ReadAutoexec(a.Data); !p.Autoexec.Whole {
		return nil, ErrNotRelease
	}
	p.Port = p.Autoexec.Port
	if s := p.Get(p.Port.Symbols); s == nil || len(s.Data) == 0 {
		return nil, ErrNotRelease
	}
	p.Version = VersionOf(p.Port, p.Autoexec.Commit, more)
	sort.Slice(p.Files, func(i, j int) bool { return p.Files[i].Name < p.Files[j].Name })
	return p, nil
}
