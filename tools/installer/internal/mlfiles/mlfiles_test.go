package mlfiles

import (
	"archive/zip"
	"bytes"
	"context"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"fmt"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"mlinstaller/cameras"
	"mlinstaller/internal/mltest"
)

var r6 = cameras.ByID("R6.190")

func TestRealReleases(t *testing.T) {
	dir := os.Getenv("MLI_TEST_ZIPS")
	if dir == "" {
		t.Skip("MLI_TEST_ZIPS is not set")
	}
	list, _ := filepath.Glob(filepath.Join(dir, "*.zip"))
	for _, f := range list {
		b, _ := os.ReadFile(f)
		p, err := OpenPackage(b, nil)
		if err != nil {
			t.Errorf("%s: %v", f, err)
			continue
		}
		if !strings.HasSuffix(f, "-v"+p.Version+".zip") {
			t.Errorf("%s recognised as %q", f, p.Version)
		}
		for _, x := range p.Files {
			if strings.HasPrefix(x.Name, "ML/modules/") && !r6.Ours(x.Name[len("ML/modules/"):]) {
				t.Errorf("%s is missing in modules.txt", x.Name)
			}
		}
	}
	if len(list) == 0 {
		t.Error("no zips")
	}
}

func TestAutoexec(t *testing.T) {
	b := mltest.Autoexec("5367574b6", 1)
	if a := ReadAutoexec(b); !a.Whole || a.Commit != "5367574b6" || VersionOf(a.Port, a.Commit, nil) != "0.6.2" {
		t.Errorf("%+v", a)
	}
	for i := 0; i < len(b); i += 997 {
		c := bytes.Clone(b)
		c[i] ^= 0x10
		if ReadAutoexec(c).Whole {
			t.Errorf("change at %d not seen", i)
		}
	}
	for _, n := range []int{0, 1, 100, 1024, 65536, len(b) - 512, len(b) - 4} {
		if ReadAutoexec(b[:n]).Whole {
			t.Errorf("cut at %d not seen", n)
		}
	}
	if v := VersionOf(r6, "abcdef012", map[string]string{"abcdef0123456789": "9.9.9"}); v != "9.9.9" {
		t.Errorf("from GitHub's tags: %q", v)
	}
	if VersionOf(r6, "", nil) != "" || VersionOf(r6, "5", nil) != "" {
		t.Error("short commit accepted")
	}
}

func TestBadZips(t *testing.T) {
	good := mltest.Files("5367574b6", 1)
	if _, err := OpenPackage(mltest.Zip(good), nil); err != nil {
		t.Fatal(err)
	}
	with := func(f func(m map[string][]byte)) []byte {
		m := map[string][]byte{}
		for k, v := range good {
			m[k] = v
		}
		f(m)
		return mltest.Zip(m)
	}
	z := mltest.Zip(good)
	flipped := bytes.Clone(z)
	flipped[bytes.Index(z, []byte("ML/modules/lua.mo"))+2000] ^= 1
	var link bytes.Buffer
	w := zip.NewWriter(&link)
	h := &zip.FileHeader{Name: "ML/link"}
	h.SetMode(os.ModeSymlink | 0o777)
	lw, _ := w.CreateHeader(h)
	lw.Write([]byte("/etc/passwd"))
	w.Close()
	for name, c := range map[string]struct {
		data []byte
		want error
	}{
		"text":            {[]byte("hello"), ErrNotZip},
		"cut":             {z[:len(z)/2], ErrNotZip},
		"flipped":         {flipped, ErrNotZip},
		"link":            {link.Bytes(), ErrNotRelease},
		"up":              {with(func(m map[string][]byte) { m["ML/../../x"] = nil }), ErrNotRelease},
		"absolute":        {with(func(m map[string][]byte) { m["/ML/x"] = nil }), ErrNotRelease},
		"backslash":       {with(func(m map[string][]byte) { m[`ML\x`] = nil }), ErrNotRelease},
		"drive":           {with(func(m map[string][]byte) { m["ML/C:x"] = nil }), ErrNotRelease},
		"same name":       {with(func(m map[string][]byte) { m["ML/readme"] = nil }), ErrNotRelease},
		"no autoexec":     {with(func(m map[string][]byte) { delete(m, AutoexecName) }), ErrNotRelease},
		"no symbols":      {with(func(m map[string][]byte) { delete(m, r6.Symbols) }), ErrNotRelease},
		"broken autoexec": {with(func(m map[string][]byte) { m[AutoexecName] = m[AutoexecName][:70000] }), ErrNotRelease},
		"other camera": {with(func(m map[string][]byte) {
			m[AutoexecName] = bytes.Replace(m[AutoexecName], []byte("Camera   : R6"), []byte("Camera   : R5"), 1)
		}), ErrNotRelease},
	} {
		if _, err := OpenPackage(c.data, nil); !errors.Is(err, c.want) {
			t.Errorf("%s: %v", name, err)
		}
	}
	// files outside ML/ are not for the card
	p, err := OpenPackage(with(func(m map[string][]byte) { m["README.txt"] = []byte("x") }), nil)
	if err != nil || p.Get("README.txt") != nil {
		t.Errorf("extra file: %v", err)
	}
}

func TestGitHub(t *testing.T) {
	data := mltest.Zip(mltest.Files("5367574b6", 1))
	sum := sha256.Sum256(data)
	digest := "sha256:" + hex.EncodeToString(sum[:])
	name, size, status, serve := "magiclantern-eosr-R6-1.9.0-v0.6.2.zip", len(data), 200, data
	var srv *httptest.Server
	srv = httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if u := r.Header.Get("User-Agent"); u != "ml-r6-card-installer" {
			t.Errorf("user agent %q", u)
		}
		switch r.URL.Path {
		case "/releases/latest":
			w.WriteHeader(status)
			fmt.Fprintf(w, `{"tag_name":"v0.6.2","assets":[{"name":"card-installer-windows.zip","size":5,"state":"uploaded","digest":"%s","browser_download_url":"%s/x"},
				{"name":"%s","size":%d,"state":"uploaded","digest":"%s","browser_download_url":"%s/f.zip"}]}`, digest, srv.URL, name, size, digest, srv.URL)
		case "/releases": // the one before the newest has the zip
			fmt.Fprintf(w, `[{"tag_name":"v9","draft":true,"assets":[{"name":"magiclantern-eosr-R6-1.9.0-v9.zip","size":1,"state":"uploaded"}]},{"tag_name":"x","assets":[]},
				{"tag_name":"older","assets":[{"name":"magiclantern-eosr-R6-1.9.0-v0.6.1.zip","size":7,"state":"uploaded","digest":"%s","browser_download_url":"%s/f.zip"}]}]`, digest, srv.URL)
		case "/tags":
			fmt.Fprint(w, `[{"name":"v9.0.0","commit":{"sha":"0123456789012345678901234567890123456789"}},{"name":"release_200D","commit":{"sha":"1123456789012345678901234567890123456789"}}]`)
		default:
			w.Write(serve)
		}
	}))
	defer srv.Close()
	defer func(a func(*cameras.Port) string, b string) { API, DownloadPrefix = a, b }(API, DownloadPrefix)
	API, DownloadPrefix = func(*cameras.Port) string { return srv.URL }, srv.URL+"/"
	ctx := context.Background()

	r, err := Latest(ctx, r6)
	if err != nil || r.Version != "0.6.2" || r.Name != name {
		t.Fatalf("%+v %v", r, err)
	}
	if b, err := Download(ctx, r, nil); err != nil || !bytes.Equal(b, data) {
		t.Errorf("download: %v", err)
	}
	if m := Tags(ctx, r6, r); VersionOf(r6, "012345678", m) != "9.0.0" || len(m) != 1 {
		t.Errorf("tags: %v", m)
	}
	if m := Tags(ctx, r6, Release{Version: "1.2", Tag: "release_200D"}); VersionOf(r6, "112345678", m) != "1.2" || len(m) != 2 {
		t.Errorf("a tag without the version: %v", m)
	}
	serve = bytes.Clone(data)
	serve[100] ^= 1
	if _, err := Download(ctx, r, nil); !errors.Is(err, ErrDamaged) {
		t.Errorf("changed download: %v", err)
	}
	serve = data[:100]
	if _, err := Download(ctx, r, nil); !errors.Is(err, ErrDamaged) {
		t.Errorf("short download: %v", err)
	}
	serve = append(bytes.Clone(data), 0)
	if _, err := Download(ctx, r, nil); !errors.Is(err, ErrDamaged) {
		t.Errorf("long download: %v", err)
	}
	digest = ""
	if _, err := Latest(ctx, r6); !errors.Is(err, ErrNoRelease) {
		t.Errorf("no checksum: %v", err)
	}
	digest, name = "sha256:"+hex.EncodeToString(sum[:]), "magiclantern-eosr-X1-1.0.0-v0.1.zip"
	if r, err := Latest(ctx, r6); err != nil || r.Version != "0.6.1" {
		t.Errorf("the newest is for another camera: %+v %v", r, err)
	}
	for code, want := range map[int]error{403: ErrLimit, 429: ErrLimit, 404: ErrNoRelease, 502: ErrOffline} {
		status = code
		if _, err := Latest(ctx, r6); !errors.Is(err, want) {
			t.Errorf("answer %d: %v", code, err)
		}
	}
	// another project with the same number
	more := map[string]string{"0123456789012345678901234567890123456789": "0.6.3"}
	if Published("e096932f9", "0.6.3", more) || !Published("012345678", "0.6.3", more) || !Published("e096932f9", "0.6.3", nil) {
		t.Error("Published")
	}
	srv.Close()
	if _, err := Latest(ctx, r6); !errors.Is(err, ErrOffline) {
		t.Errorf("offline: %v", err)
	}
}
