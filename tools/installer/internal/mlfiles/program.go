package mlfiles

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"regexp"
	"strconv"
	"strings"

	"mlinstaller/cameras"
)

// The installer itself is in every release too, next to the zip for the cameras.

const (
	sumsName   = "SHA256SUMS.txt" // made by build/, in every release
	maxProgram = 64 << 20
)

// Program is a newer version of this program.
type Program struct {
	Version string
	Name    string // of the file for this system
	url     string
	size    int64
	sha256  string
	sums    string // address of SHA256SUMS.txt
}

var reNumber = regexp.MustCompile(`^[0-9]{1,6}(\.[0-9]{1,6}){1,3}$`)

// Newer compares two versions number by number: 0.10.0 is newer than 0.9.0. Anything that isn't just numbers ("dev",
// "0.8.0-test") is never newer, and nothing is newer than it: only released programs update themselves.
func Newer(a, b string) bool {
	if !reNumber.MatchString(a) || !reNumber.MatchString(b) {
		return false
	}
	x, y := strings.Split(a, "."), strings.Split(b, ".")
	for i := range max(len(x), len(y)) {
		var m, n int
		if i < len(x) {
			m, _ = strconv.Atoi(x[i])
		}
		if i < len(y) {
			n, _ = strconv.Atoi(y[i])
		}
		if m != n {
			return m > n
		}
	}
	return false
}

// file finds one file of a release. nil: it isn't there, or not in a way that can be used.
func (j Listing) file(name string, limit int64) *Program {
	for _, a := range j.Assets {
		if a.Name == name && a.State == "uploaded" && a.Size > 0 && a.Size <= limit && reDigest.MatchString(a.Digest) &&
			strings.HasPrefix(a.URL, DownloadPrefix) && strings.HasSuffix(a.URL, "/releases/download/"+j.Tag+"/"+name) {
			return &Program{Name: name, url: a.URL, size: a.Size, sha256: a.Digest[7:]}
		}
	}
	return nil
}

// ProgramFor looks in the newest release of the project for a program newer than the one that runs, which is version
// have and is published as name. nil: there is none. The version of the program is the tag of its release.
func (j Listing) ProgramFor(ctx context.Context, have, name string) *Program {
	version := strings.TrimPrefix(j.Tag, "v")
	if name == "" || j.Draft || j.Prerelease || !Newer(version, have) {
		return nil
	}
	p, sums := j.file(name, maxProgram), j.file(sumsName, 64<<10)
	if p == nil || sums == nil {
		return nil
	}
	p.Version, p.sums = version, sums.url
	// A release can carry the program of an earlier one, when nothing has changed in it. Then the one that runs is the
	// newest. If GitHub doesn't say, the version inside the file is looked at later, before anything is replaced.
	tag := strings.TrimSuffix(j.Tag, version) + have
	if b, err := get(ctx, API(&cameras.Port{})+"/releases/tags/"+tag, 4<<20, nil); err == nil {
		var mine Listing
		if json.Unmarshal(b, &mine) == nil && mine.Tag == tag {
			if m := mine.file(name, maxProgram); m != nil && m.sha256 == p.sha256 {
				return nil
			}
		}
	}
	return p
}

// DownloadProgram gets the file, and checks it against SHA256SUMS.txt of the same release and against what GitHub says.
func DownloadProgram(ctx context.Context, p *Program, progress func(percent int)) ([]byte, error) {
	list, err := get(ctx, p.sums, 64<<10, nil)
	if err != nil {
		return nil, err
	}
	want := ""
	for line := range strings.Lines(string(list)) {
		if f := strings.Fields(line); len(f) == 2 && strings.TrimPrefix(f[1], "*") == p.Name {
			if want != "" {
				return nil, ErrDamaged // twice
			}
			want = strings.ToLower(f[0])
		}
	}
	if want != p.sha256 {
		return nil, ErrDamaged
	}
	b, err := get(ctx, p.url, p.size, func(done int64) { progress(int(done * 100 / p.size)) })
	if err != nil {
		return nil, err
	}
	sum := sha256.Sum256(b)
	if int64(len(b)) != p.size || hex.EncodeToString(sum[:]) != want {
		return nil, ErrDamaged
	}
	return b, nil
}
