package mlfiles

import (
	"bytes"
	"context"
	"crypto/sha256"
	"errors"
	"fmt"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"

	"mlinstaller/cameras"
)

func TestNewer(t *testing.T) {
	for _, c := range []struct {
		a, b string
		want bool
	}{
		{"0.10.0", "0.9.0", true}, {"0.9.0", "0.10.0", false}, {"1.0.0", "0.99.99", true}, {"0.7.1", "0.7.0", true},
		{"0.7.0", "0.7.0", false}, {"0.7", "0.7.0", false}, {"0.7.0.1", "0.7.0", true}, {"0.6.9", "0.7.0", false},
		{"0.8.0", "dev", false}, {"dev", "0.8.0", false}, {"0.8.0-rc1", "0.7.0", false}, {"0.8.0", "0.7.0-test", false}, {"0.8.0", "", false},
		{"", "0.7.0", false}, {"8", "0.7.0", false}, {"99999999999999999999.0", "0.7.0", false}, {"v0.8.0", "0.7.0", false},
	} {
		if got := Newer(c.a, c.b); got != c.want {
			t.Errorf("%q newer than %q: %v", c.a, c.b, got)
		}
	}
}

func TestProgram(t *testing.T) {
	const name = "Program-Linux.tar.gz"
	data := bytes.Repeat([]byte("new program "), 5000)
	sum := fmt.Sprintf("%x", sha256.Sum256(data))
	list := "0000  other\n" + sum + "  " + name + "\n"
	serve, mine, code := data, "", 200
	files := func(url string, j string) string {
		return strings.ReplaceAll(j, "URL", url+"/releases/download/v0.10.0/")
	}
	entry := func(n string, b []byte) string {
		return fmt.Sprintf(`{"name":%q,"state":"uploaded","size":%d,"digest":"sha256:%x","browser_download_url":"URL%s"}`, n, len(b), sha256.Sum256(b), n)
	}
	latest := `{"tag_name":"v0.10.0","assets":[` + entry(name, data) + "," + entry(sumsName, []byte(list)) + `]}`
	var srv *httptest.Server
	srv = httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.WriteHeader(code)
		switch r.URL.Path {
		case "/releases/latest":
			fmt.Fprint(w, files(srv.URL, latest))
		case "/releases/tags/v0.9.0":
			fmt.Fprint(w, files(srv.URL, mine))
		case "/releases/download/v0.10.0/" + name:
			w.Write(serve)
		case "/releases/download/v0.10.0/" + sumsName:
			fmt.Fprint(w, list)
		}
	}))
	defer srv.Close()
	defer func(a func(*cameras.Port) string, b string) { API, DownloadPrefix = a, b }(API, DownloadPrefix)
	API, DownloadPrefix = func(*cameras.Port) string { return srv.URL }, srv.URL+"/"
	ctx := context.Background()
	look := func(have string) *Program {
		t.Helper()
		j, err := Newest(ctx, &cameras.Port{})
		if err != nil {
			t.Fatal(err)
		}
		return j.ProgramFor(ctx, have, name)
	}

	p := look("0.9.0")
	if p == nil || p.Version != "0.10.0" {
		t.Fatalf("%+v", p)
	}
	last := 0
	if b, err := DownloadProgram(ctx, p, func(n int) { last = n }); err != nil || !bytes.Equal(b, data) || last != 100 {
		t.Errorf("download: %v, %d%%", err, last)
	}
	for _, have := range []string{"0.10.0", "0.11.0", "1.0", "dev", "test", ""} {
		if look(have) != nil {
			t.Errorf("offered to %q", have)
		}
	}
	good := latest
	for what, j := range map[string]string{
		"no program":              strings.Replace(good, name, "Program-Mac.zip", 1),
		"no checksums":            strings.Replace(good, sumsName, "other.txt", 1),
		"still being uploaded":    strings.Replace(good, "uploaded", "starter", 1),
		"no digest":               strings.Replace(good, "sha256:", "", 1),
		"too large":               strings.Replace(good, fmt.Sprintf(`"size":%d`, len(data)), `"size":99999999`, 1),
		"from another place":      strings.Replace(good, "URL"+name, "https://example.com/releases/download/v0.10.0/"+name, 1),
		"of another release":      strings.Replace(good, "URL"+name, "URL../v0.1.0/"+name, 1),
		"before the real release": strings.Replace(good, `"assets"`, `"prerelease":true,"assets"`, 1),
		"a tag without a version": strings.Replace(good, `"v0.10.0"`, `"nightly"`, 1),
	} {
		if latest = j; look("0.9.0") != nil {
			t.Errorf("offered: %s", what)
		}
	}
	latest = good

	// the release before had the same file: there is nothing newer in this one
	mine = strings.Replace(good, `"v0.10.0"`, `"v0.9.0"`, 1)
	mine = strings.ReplaceAll(mine, "URL", srv.URL+"/releases/download/v0.9.0/")
	if look("0.9.0") != nil {
		t.Error("offered the same program again")
	}
	mine = ""

	for what, b := range map[string][]byte{"changed": append([]byte("x"), data[1:]...), "short": data[:len(data)-1], "long": append(bytes.Clone(data), 0), "empty": nil} {
		serve = b
		if _, err := DownloadProgram(ctx, p, func(int) {}); !errors.Is(err, ErrDamaged) {
			t.Errorf("%s download: %v", what, err)
		}
	}
	serve = data
	whole := list
	for _, list = range []string{"", "<html>", strings.Replace(whole, sum, sum[:63]+"g", 1), whole + whole, sum + "  other\n"} {
		if _, err := DownloadProgram(ctx, p, func(int) {}); !errors.Is(err, ErrDamaged) {
			t.Errorf("list %q: %v", list, err)
		}
	}
	code = 403
	if _, err := DownloadProgram(ctx, p, func(int) {}); !errors.Is(err, ErrLimit) {
		t.Errorf("%v", err)
	}
}

// A download goes on only at GitHub's own addresses, and never without encryption.
func TestRedirect(t *testing.T) {
	at := func(u string) *http.Request { r, _ := http.NewRequest("GET", u, nil); return r }
	from := []*http.Request{at("https://github.com/a/b/releases/download/v1.0/x")}
	for u, ok := range map[string]bool{
		"https://release-assets.githubusercontent.com/x": true, "https://objects.githubusercontent.com/x": true, "https://github.com/c/d/x": true, "https://api.github.com/repositories/1": true,
		"http://github.com/x": false, "https://example.com/x": false, "https://githubusercontent.com.example.com/x": false, "https://evilgithubusercontent.com/x": false, "file:///etc/passwd": false,
	} {
		if err := client.CheckRedirect(at(u), from); (err == nil) != ok {
			t.Errorf("%s: %v", u, err)
		}
	}
}
