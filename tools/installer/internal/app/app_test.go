package app

import (
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"net/http/httptest"
	"os"
	"regexp"
	"strings"
	"testing"
	"time"

	"mlinstaller/cameras"
)

func TestCleaner(t *testing.T) {
	c := cleaner("/home/mrossi", []string{"mrossi", "Maria Rossi", "Maria", "Rossi", "PC-MARIA", "ab"})
	in := "open /home/mrossi/.config/x: on pc-maria, /media/mrossi/CARD, Maria Rossi, marianne, lab"
	if got := c(in); got != "open ~/.config/x: on ***, /media/***/CARD, ***, marianne, lab" {
		t.Errorf("%s", got)
	}
}

func start(t *testing.T) (a *App, url string) {
	t.Setenv("XDG_CONFIG_HOME", t.TempDir())
	t.Setenv("AppData", t.TempDir())
	t.Setenv("HOME", t.TempDir())
	a, err := New("test")
	if err != nil {
		t.Fatal(err)
	}
	url, _, err = a.Serve()
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(a.Quit)
	return a, url
}

func ask(t *testing.T, method, url string, header map[string]string) int {
	t.Helper()
	r, _ := http.NewRequest(method, url, strings.NewReader("{}"))
	for k, v := range header {
		if k == "Host" {
			r.Host = v
		} else {
			r.Header.Set(k, v)
		}
	}
	resp, err := http.DefaultClient.Do(r)
	if err != nil {
		t.Fatal(err)
	}
	defer resp.Body.Close()
	io.Copy(io.Discard, resp.Body)
	if resp.Header.Get("Access-Control-Allow-Origin") != "" {
		t.Error("other sites are let in")
	}
	return resp.StatusCode
}

func TestOnlyOurPage(t *testing.T) {
	_, url := start(t)
	host := strings.Split(url, "/")[2]
	own := map[string]string{"X-Card-Installer": "1"}
	for _, c := range []struct {
		name, method, url string
		header            map[string]string
		want              int
	}{
		{"page", "GET", url, nil, 200},
		{"info", "GET", url + "api/info", nil, 200},
		{"no secret", "GET", "http://" + host + "/", nil, 403},
		{"no secret, api", "GET", "http://" + host + "/api/cards", nil, 403},
		{"wrong secret", "GET", strings.Replace(url, url[len(url)-9:], "00000000/", 1) + "api/info", nil, 403},
		{"other host name", "GET", url + "api/info", map[string]string{"Host": "evil.example:80"}, 403},
		{"localhost", "GET", url + "api/info", map[string]string{"Host": strings.Replace(host, "127.0.0.1", "localhost", 1)}, 403},
		{"other site", "GET", url + "api/info", map[string]string{"Origin": "https://evil.example"}, 403},
		{"other site's link", "GET", url, map[string]string{"Sec-Fetch-Site": "cross-site"}, 403},
		{"form of another site", "POST", url + "api/quit", nil, 403},
		{"strange method", "PUT", url + "api/info", own, 403},
		{"options", "OPTIONS", url + "api/info", nil, 403},
		{"unknown job", "POST", url + "api/job", own, 409},
		{"above the files", "GET", url + "../app.go", nil, 403},
	} {
		if got := ask(t, c.method, c.url, c.header); got != c.want {
			t.Errorf("%s: %d", c.name, got)
		}
	}
}

// The address on the browser's command line works until the page is open. Opening the program twice shows the same page.
func TestTicket(t *testing.T) {
	a, url := start(t)
	get := func(u string) (int, string) {
		r, err := http.Get(u)
		if err != nil {
			t.Fatal(err)
		}
		r.Body.Close()
		return r.StatusCode, r.Request.URL.String()
	}
	first := a.Ticket()
	for range 2 {
		if code, at := get(first); code != 200 || at != url {
			t.Errorf("%d at %s", code, at)
		}
	}
	second := Running()
	if code, at := get(second); second == "" || code != 200 || at != url {
		t.Errorf("already open: %q %d at %s", second, code, at)
	}
	// an old file, and another program that answers on that port
	evil := ""
	other := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { fmt.Fprintf(w, `{"url":%q}`, evil) }))
	defer other.Close()
	keep, _ := os.ReadFile(a.pageFile())
	os.WriteFile(a.pageFile(), []byte(other.URL+"/0123/"), 0o600)
	hex48 := strings.Repeat("ab", 24)
	for _, evil = range []string{"file:///tmp/x.desktop", "https://example.com/open/" + hex48, other.URL + "/open/../x", other.URL + "/open/" + hex48 + "?x", "http://127.0.0.1:1/open/" + hex48} {
		if u := Running(); u != "" {
			t.Errorf("would open %q", u)
		}
	}
	os.WriteFile(a.pageFile(), keep, 0o600)
	page, err := http.Get(url + "api/alive")
	if err != nil {
		t.Fatal(err)
	}
	defer page.Body.Close()
	time.Sleep(50 * time.Millisecond)
	for _, u := range []string{first, second, first[:len(first)-4] + "0000"} {
		if code, _ := get(u); code != 403 {
			t.Errorf("used ticket: %d", code)
		}
	}
	if code := ask(t, "GET", a.Ticket(), map[string]string{"Sec-Fetch-Site": "cross-site"}); code != 403 {
		t.Errorf("from another site: %d", code)
	}
}

func TestQuitAndAlive(t *testing.T) {
	a, url := start(t)
	resp, err := http.Get(url + "api/alive")
	if err != nil {
		t.Fatal(err)
	}
	time.Sleep(50 * time.Millisecond)
	a.mu.Lock()
	n := a.pages
	a.mu.Unlock()
	if n != 1 {
		t.Errorf("%d pages", n)
	}
	resp.Body.Close()
	ask(t, "POST", url+"api/quit", map[string]string{"X-Card-Installer": "1"})
	select {
	case <-a.quit:
	case <-time.After(time.Second):
		t.Error("didn't quit")
	}
}

// Closing the tab ends the program after a few seconds; a reload of the page doesn't.
func TestTabClosed(t *testing.T) {
	a, url := start(t)
	open := func() *http.Response {
		r, err := http.Get(url + "api/alive")
		if err != nil {
			t.Fatal(err)
		}
		time.Sleep(50 * time.Millisecond)
		return r
	}
	bye := func(r *http.Response) {
		r.Body.Close()
		ask(t, "POST", url+"api/bye", map[string]string{"X-Card-Installer": "1"})
	}
	bye(open())
	again := open()
	select {
	case <-a.quit:
		t.Fatal("a reload ended the program")
	case <-time.After(byeGrace + 2*time.Second):
	}
	bye(again)
	select {
	case <-a.quit:
	case <-time.After(byeGrace + 3*time.Second):
		t.Error("still running after the page was closed")
	}
}

// The program is opened again just after its tab was closed.
func TestOpenedAgain(t *testing.T) {
	a, url := start(t)
	r, err := http.Get(url + "api/alive")
	if err != nil {
		t.Fatal(err)
	}
	time.Sleep(50 * time.Millisecond)
	r.Body.Close()
	ask(t, "POST", url+"api/bye", map[string]string{"X-Card-Installer": "1"})
	time.Sleep(byeGrace - 2*time.Second)
	if Running() == "" {
		t.Error("not found")
	}
	select {
	case <-a.quit:
		t.Error("ended while the browser was opening")
	case <-time.After(4 * time.Second):
	}
}

// Every text that the program or the page can ask for exists, and none is left over.
func TestTexts(t *testing.T) {
	b, err := webFiles.ReadFile("web/texts.en.json")
	if err != nil {
		t.Fatal(err)
	}
	var texts map[string]any
	if err := json.Unmarshal(b, &texts); err != nil {
		t.Fatal(err)
	}
	problems := texts["problems"].(map[string]any)
	reasons := texts["refuse"].(map[string]any)
	src := ""
	for _, f := range []string{"app.go", "program.go", "../helper/helper.go", "../disk/disk.go"} {
		s, err := os.ReadFile(f)
		if err != nil {
			t.Fatal(err)
		}
		src += string(s)
	}
	for _, m := range regexp.MustCompile(`(?:Problem\{(?:Code: )?|(?:= +))"([a-z]+(?:-[a-z]+)+)"`).FindAllStringSubmatch(src, -1) {
		if problems[m[1]] == nil && m[1] != "bad-request" && m[1] != "no-autoexec" {
			t.Errorf("no text for the problem %q", m[1])
		}
	}
	for k := range problems {
		if !strings.Contains(src, `"`+k+`"`) && !strings.HasPrefix(k, "zip-") {
			t.Errorf("problem %q is never used", k)
		}
	}
	for _, k := range []string{"no-partition", "bad-size", "not-whole-card", "bad-fs", "locked", "too-big-for-unlock", "fs-for-unlock", "not-mounted", "unreadable", "no-access"} {
		if reasons[k] == nil {
			t.Errorf("no text for the card reason %q", k)
		}
	}
	// a camera changes texts that exist, and only those
	var inside func(path string, base, more any)
	inside = func(path string, base, more any) {
		m, ok := more.(map[string]any)
		b, ok2 := base.(map[string]any)
		if !ok {
			if base == nil {
				t.Errorf("%s: there is no such text", path)
			}
			return
		}
		for k, v := range m {
			if !ok2 || b[k] == nil {
				t.Errorf("%s.%s: there is no such text", path, k)
				continue
			}
			inside(path+"."+k, b[k], v)
		}
	}
	for _, p := range cameras.All {
		var more map[string]any
		if err := json.Unmarshal(p.Texts, &more); err != nil {
			t.Fatal(err)
		}
		texts["cameras "+p.ID] = more // for the words below
		for k, v := range more {
			inside(p.ID+"."+k, texts[k], v)
		}
	}
	// no word of the trade in what a beginner reads
	var walk func(path string, v any)
	walk = func(path string, v any) {
		switch x := v.(type) {
		case map[string]any:
			for k, y := range x {
				walk(path+"."+k, y)
			}
		case []any:
			for _, y := range x {
				walk(path, y)
			}
		case string:
			if strings.Contains(path, ".details") {
				return
			}
			for _, w := range []string{"boot sector", "partition", "flag", "sha-256", "checksum", "volume", "mount", "FAT32", "exFAT", "sector"} {
				// "Removable Volumes" is what the Mac itself writes next to the switch
				if strings.Contains(strings.ToLower(strings.ReplaceAll(x, "**Removable Volumes**", "")), strings.ToLower(w)) {
					t.Errorf("%s uses %q", path, w)
				}
			}
		}
	}
	walk("", texts)
}
