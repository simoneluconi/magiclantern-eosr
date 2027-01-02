package mlfiles

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/url"
	"regexp"
	"strings"
	"time"

	"mlinstaller/cameras"
)

// API and DownloadPrefix are variables only for the tests. The prefix has no name of a repository in it: GitHub still
// answers under the old name after a repository is renamed, but with addresses that have the new one. What is
// downloaded is checked against the SHA-256 anyway.
var (
	API            = func(p *cameras.Port) string { return "https://api.github.com/repos/" + p.GitHub() }
	DownloadPrefix = "https://github.com/"
)

var (
	ErrOffline   = errors.New("GitHub can't be reached")
	ErrLimit     = errors.New("GitHub has had too many questions from this address")
	ErrNoRelease = errors.New("no usable release found")
	ErrDamaged   = errors.New("the download doesn't match its checksum")
)

// Release is the newest published release.
type Release struct {
	Version string `json:"version"`
	Name    string `json:"name"`
	URL     string `json:"url"`
	Size    int64  `json:"size"`
	SHA256  string `json:"sha256"`
	Tag     string `json:"tag"` // usually "v" and the version
}

var (
	reVersion = regexp.MustCompile(`^[0-9][0-9A-Za-z.\-]{0,30}$`)
	reDigest  = regexp.MustCompile(`^sha256:[0-9a-f]{64}$`)
)

var client = &http.Client{
	Timeout: 3 * time.Minute,
	CheckRedirect: func(r *http.Request, via []*http.Request) error {
		if len(via) > 5 || r.URL.Scheme != via[0].URL.Scheme || r.URL.Host != via[0].URL.Host && !ofGitHub(r.URL.Hostname()) {
			return errors.New("unexpected redirect")
		}
		return nil
	},
}

// ofGitHub: a download starts at github.com and goes on at one of the others.
func ofGitHub(host string) bool {
	return host == "github.com" || host == "api.github.com" || strings.HasSuffix(host, ".githubusercontent.com")
}

func get(ctx context.Context, address string, limit int64, progress func(done int64)) ([]byte, error) {
	r, err := http.NewRequestWithContext(ctx, "GET", address, nil)
	if err != nil {
		return nil, err
	}
	r.Header.Set("User-Agent", "ml-r6-card-installer")
	resp, err := client.Do(r)
	if err != nil {
		return nil, fmt.Errorf("%w: %v", ErrOffline, errors.Unwrap(err))
	}
	defer resp.Body.Close()
	switch resp.StatusCode {
	case 200:
	case 403, 429:
		return nil, fmt.Errorf("%w: answer %d", ErrLimit, resp.StatusCode)
	case 404: // no release yet, or no such repository
		return nil, fmt.Errorf("%w: answer 404", ErrNoRelease)
	default:
		return nil, fmt.Errorf("%w: answer %d", ErrOffline, resp.StatusCode)
	}
	var out []byte
	buf := make([]byte, 64<<10)
	for {
		n, err := resp.Body.Read(buf)
		if out = append(out, buf[:n]...); int64(len(out)) > limit {
			return nil, ErrDamaged
		}
		if progress != nil {
			progress(int64(len(out)))
		}
		if err == io.EOF {
			return out, nil
		}
		if err != nil {
			return nil, fmt.Errorf("%w: download interrupted", ErrOffline)
		}
	}
}

// Listing is what GitHub says of a release.
type Listing struct {
	Tag               string `json:"tag_name"`
	Draft, Prerelease bool
	Assets            []struct {
		Name, State, Digest string
		Size                int64
		URL                 string `json:"browser_download_url"`
	}
}

// zipFor finds the zip for a camera in a release. Its version is in its name: with more cameras in one repository the tag
// may be another.
func (j Listing) zipFor(p *cameras.Port) (Release, error) {
	for _, a := range j.Assets {
		version, ok := strings.CutPrefix(a.Name, p.ZipPrefix)
		version, zip := strings.CutSuffix(version, ".zip")
		if !ok || !zip || !reVersion.MatchString(version) || a.State != "uploaded" {
			continue
		}
		if !reDigest.MatchString(a.Digest) || a.Size <= 0 || a.Size > MaxZip || !strings.HasPrefix(a.URL, DownloadPrefix) {
			return Release{}, ErrNoRelease
		}
		if _, err := url.Parse(a.URL); err != nil {
			return Release{}, ErrNoRelease
		}
		return Release{version, a.Name, a.URL, a.Size, a.Digest[7:], j.Tag}, nil
	}
	return Release{}, errNotHere
}

var errNotHere = errors.New("no zip for this camera in this release")

// Newest asks GitHub for the newest release in the repository of a camera.
func Newest(ctx context.Context, p *cameras.Port) (Listing, error) {
	var j Listing
	b, err := get(ctx, API(p)+"/releases/latest", 4<<20, nil)
	if err == nil && json.Unmarshal(b, &j) != nil {
		err = ErrNoRelease
	}
	return j, err
}

// Latest finds the newest release for a camera.
func Latest(ctx context.Context, p *cameras.Port) (Release, error) {
	j, err := Newest(ctx, p)
	if err != nil {
		return Release{}, err
	}
	return j.For(ctx, p)
}

// For a camera, usually this release is the right one. If it's for other cameras only, it's the newest before it that
// has the zip.
func (j Listing) For(ctx context.Context, p *cameras.Port) (Release, error) {
	if r, err := j.zipFor(p); err != errNotHere {
		return r, err
	}
	b, err := get(ctx, API(p)+"/releases?per_page=50", 16<<20, nil)
	if err != nil {
		return Release{}, err
	}
	var all []Listing
	if json.Unmarshal(b, &all) != nil {
		return Release{}, ErrNoRelease
	}
	for _, j := range all {
		if r, err := j.zipFor(p); !j.Draft && !j.Prerelease && err != errNotHere {
			return r, err
		}
	}
	return Release{}, ErrNoRelease
}

// Tags returns commit -> version for what is published on GitHub, to name releases newer than this program. The
// version is in the tag ("v0.6.3"); for the newest release, which has any tag, in the name of its zip.
func Tags(ctx context.Context, p *cameras.Port, newest Release) map[string]string {
	b, err := get(ctx, API(p)+"/tags?per_page=100", 4<<20, nil)
	if err != nil {
		return nil
	}
	var j []struct {
		Name   string
		Commit struct{ SHA string }
	}
	if json.Unmarshal(b, &j) != nil {
		return nil
	}
	m := map[string]string{}
	for _, t := range j {
		v, ok := strings.CutPrefix(t.Name, "v")
		if t.Name == newest.Tag && newest.Tag != "" {
			v, ok = newest.Version, true
		}
		if ok && len(t.Commit.SHA) == 40 {
			m[t.Commit.SHA] = v
		}
	}
	return m
}

// Download gets the zip of a release and checks its size and SHA-256 against what GitHub's API said.
func Download(ctx context.Context, r Release, progress func(done int64)) ([]byte, error) {
	b, err := get(ctx, r.URL, r.Size, progress)
	if err != nil {
		return nil, err
	}
	sum := sha256.Sum256(b)
	if int64(len(b)) != r.Size || hex.EncodeToString(sum[:]) != r.SHA256 {
		return nil, ErrDamaged
	}
	return b, nil
}
