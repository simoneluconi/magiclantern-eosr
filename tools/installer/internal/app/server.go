package app

import (
	"context"
	"crypto/rand"
	"embed"
	"encoding/hex"
	"encoding/json"
	"errors"
	"io"
	"io/fs"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"time"

	"mlinstaller/cameras"
	"mlinstaller/internal/mlfiles"
	"mlinstaller/project"
)

//go:embed web
var webFiles embed.FS

var pageSystem = runtime.GOOS // which texts the page shows

const (
	pageGrace  = 3 * time.Minute  // without an open page: long enough for a browser that puts the tab to sleep
	byeGrace   = 6 * time.Second  // when the page said that it was closed: a reload comes back at once
	startGrace = 10 * time.Minute // for the first page to open
)

// Serve listens on this computer only and returns the address of the page.
func (a *App) Serve() (url string, wait func(), err error) {
	secret := make([]byte, 24)
	if _, err := rand.Read(secret); err != nil {
		return "", nil, err
	}
	return a.serve("127.0.0.1:0", hex.EncodeToString(secret))
}

func (a *App) serve(host, token string) (url string, wait func(), err error) {
	a.token = token
	if err := a.listen(host); err != nil {
		return "", nil, err
	}
	url = "http://" + a.host + "/" + token + "/"
	os.WriteFile(a.pageFile(), []byte(url), 0o600) // see Running
	go a.watchPages()
	return url, func() {
		<-a.quit
		if a.handed.Load() {
			return // a newer version of this program has the page now
		}
		os.Remove(a.pageFile())
		time.Sleep(300 * time.Millisecond) // the answer to "quit" goes out first
		ctx, cancel := context.WithTimeout(context.Background(), time.Second)
		defer cancel()
		a.server.Shutdown(ctx)
		a.server.Close()
	}, nil
}

func (a *App) listen(host string) error {
	l, err := net.Listen("tcp4", host)
	if err != nil {
		return err
	}
	a.host = l.Addr().String()
	a.server = &http.Server{Handler: a.guard(a.host, a.token, a.routes()), ReadHeaderTimeout: 10 * time.Second}
	go a.server.Serve(l)
	return nil
}

// stopListening leaves the address to somebody else.
func (a *App) stopListening() { a.server.Close() }

func (a *App) pageFile() string { return filepath.Join(a.dir, "page.txt") }

// Running finds this program already open, and returns an address for its page, or "". Two of them at once would
// work on the same card without knowing of each other.
func Running() string {
	base, err := os.UserConfigDir()
	if err != nil {
		return ""
	}
	b, err := os.ReadFile((&App{dir: filepath.Join(base, project.This.DataFolder)}).pageFile())
	if err != nil || !strings.HasPrefix(string(b), "http://127.0.0.1:") {
		return ""
	}
	resp, err := (&http.Client{Timeout: 2 * time.Second}).Get(string(b) + "api/ticket")
	if err != nil {
		return ""
	}
	defer resp.Body.Close()
	var j struct{ URL string }
	if resp.StatusCode != 200 || json.NewDecoder(io.LimitReader(resp.Body, 4096)).Decode(&j) != nil {
		return ""
	}
	// The file may be old, and another program may have that port now. What it says is going to be opened: only a
	// ticket, and only at the same place
	at, ok := strings.CutPrefix(j.URL, "http://"+resp.Request.URL.Host+"/open/")
	if _, err := hex.DecodeString(at); !ok || err != nil || len(at) != 48 {
		return ""
	}
	return j.URL
}

// Ticket is an address that leads to the page until a page has opened. The browser is started with this one: the
// command line of a program can be read by other users of the same computer, and the real address must stay secret.
func (a *App) Ticket() string {
	b := make([]byte, 24)
	if _, err := rand.Read(b); err != nil {
		panic(err)
	}
	t := hex.EncodeToString(b)
	a.mu.Lock()
	a.tickets[t] = true
	a.bye, a.lastPage = false, time.Now() // somebody is coming
	a.mu.Unlock()
	return "http://" + a.host + "/open/" + t
}

// guard lets only our own page in: right host name (no DNS tricks), right secret in the address, and no request
// started by another site.
func (a *App) guard(host, token string, next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		h := w.Header()
		h.Set("Content-Security-Policy", "default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' data:; connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'")
		h.Set("Referrer-Policy", "no-referrer")
		h.Set("X-Content-Type-Options", "nosniff")
		h.Set("Cross-Origin-Resource-Policy", "same-origin")
		h.Set("Cache-Control", "no-store")
		prefix := "/" + token + "/"
		origin, site := r.Header.Get("Origin"), r.Header.Get("Sec-Fetch-Site")
		ticket, isTicket := strings.CutPrefix(r.URL.Path, "/open/")
		if r.Host == host && isTicket && origin == "" && (site == "" || site == "none") && r.Method == "GET" {
			a.mu.Lock()
			ok := a.tickets[ticket]
			a.mu.Unlock()
			if ok {
				http.Redirect(w, r, prefix, http.StatusSeeOther)
			} else {
				http.Error(w, "This address worked only once. Close this page and open the Magic Lantern installer again.", http.StatusForbidden)
			}
			return
		}
		if r.Host != host || !strings.HasPrefix(r.URL.Path, prefix) ||
			origin != "" && origin != "http://"+host ||
			site != "" && site != "same-origin" && site != "none" ||
			r.Method != "GET" && (r.Method != "POST" || r.Header.Get("X-Card-Installer") != "1") {
			http.Error(w, "Not allowed", http.StatusForbidden)
			return
		}
		http.StripPrefix(prefix[:len(prefix)-1], next).ServeHTTP(w, r)
		// what the handler hasn't read: closing with it still there can lose the answer on Windows
		io.Copy(io.Discard, io.LimitReader(r.Body, 4096))
	})
}

func send(w http.ResponseWriter, v any) {
	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(v)
}

func (a *App) routes() http.Handler {
	m := http.NewServeMux()
	web, _ := fs.Sub(webFiles, "web")
	m.Handle("GET /", http.FileServerFS(web))
	m.HandleFunc("GET /licences.txt", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "text/plain; charset=utf-8")
		b, _ := webFiles.ReadFile("web/licences.txt")
		io.WriteString(w, "The source of this program: "+project.This.Page()+"\n\n"+string(b))
	})
	m.HandleFunc("GET /api/info", func(w http.ResponseWriter, r *http.Request) {
		type view struct {
			ID       string          `json:"id"`
			Name     string          `json:"name"`
			Firmware string          `json:"firmware"`
			Unlock   bool            `json:"unlock"`
			Zip      string          `json:"zip"`
			Page     string          `json:"page"` // with its releases
			Texts    json.RawMessage `json:"texts"`
		}
		var list []view
		for _, p := range cameras.All {
			list = append(list, view{p.ID, p.Name, p.Firmware, p.Unlock != nil, p.ZipPrefix, "https://github.com/" + p.GitHub(), p.Texts})
		}
		send(w, map[string]any{"system": pageSystem, "version": a.Version, "links": project.This.Links(pageSystem), "cameras": list})
	})
	m.HandleFunc("GET /api/ticket", func(w http.ResponseWriter, r *http.Request) { send(w, map[string]string{"url": a.Ticket()}) })
	m.HandleFunc("POST /api/cancel", func(w http.ResponseWriter, r *http.Request) { send(w, a.Cancel()) })
	m.HandleFunc("GET /api/cards", func(w http.ResponseWriter, r *http.Request) {
		cards := a.Cards()
		releases := a.Releases(r.URL.Query().Get("port"), cards) // first: it may ask GitHub for the program too
		send(w, map[string]any{"cards": cards, "releases": releases, "version": a.Version, "program": a.NewerProgram()})
	})
	m.HandleFunc("GET /api/log", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "text/plain; charset=utf-8")
		io.WriteString(w, a.log.String())
	})
	m.HandleFunc("GET /api/job", func(w http.ResponseWriter, r *http.Request) {
		a.mu.Lock()
		b, _ := json.Marshal(a.job)
		a.mu.Unlock()
		w.Header().Set("Content-Type", "application/json")
		w.Write(b)
	})
	m.HandleFunc("POST /api/job", func(w http.ResponseWriter, r *http.Request) {
		var q struct {
			Type, Card, Port string
			Force            bool
		}
		if err := json.NewDecoder(io.LimitReader(r.Body, 4096)).Decode(&q); err != nil {
			http.Error(w, "bad request", http.StatusBadRequest)
			return
		}
		id, err := a.Start(q.Type, q.Card, q.Port, q.Force)
		if err != nil {
			http.Error(w, err.Error(), http.StatusConflict)
			return
		}
		send(w, map[string]int{"id": id})
	})
	m.HandleFunc("POST /api/program", func(w http.ResponseWriter, r *http.Request) {
		id, err := a.UpdateProgram()
		if err != nil {
			http.Error(w, err.Error(), http.StatusConflict)
			return
		}
		send(w, map[string]int{"id": id})
	})
	m.HandleFunc("POST /api/zip", func(w http.ResponseWriter, r *http.Request) {
		data, err := io.ReadAll(http.MaxBytesReader(w, r.Body, mlfiles.MaxZip))
		if err != nil {
			send(w, map[string]string{"error": "zip-damaged"})
			return
		}
		v, err := a.useZip(data, r.URL.Query().Get("port"))
		switch {
		case errors.Is(err, mlfiles.ErrNotZip):
			send(w, map[string]string{"error": "zip-damaged"})
		case err != nil:
			send(w, map[string]string{"error": "zip-wrong"})
		default:
			send(w, map[string]string{"version": v})
		}
	})
	m.HandleFunc("POST /api/quit", func(w http.ResponseWriter, r *http.Request) {
		if a.working() {
			http.Error(w, "still working", http.StatusConflict)
			return
		}
		send(w, true)
		a.Quit()
	})
	// the tab was closed: end soon, so that a second double click on the program opens a new page
	m.HandleFunc("POST /api/bye", func(w http.ResponseWriter, r *http.Request) {
		a.mu.Lock()
		a.bye, a.lastPage = true, time.Now()
		a.mu.Unlock()
		send(w, true)
	})
	m.HandleFunc("GET /api/alive", a.alive)
	return m
}

// alive stays open as long as the page does.
func (a *App) alive(w http.ResponseWriter, r *http.Request) {
	a.mu.Lock()
	a.pages++
	a.bye = false
	clear(a.tickets)
	a.mu.Unlock()
	defer func() {
		a.mu.Lock()
		a.pages--
		a.lastPage = time.Now()
		a.mu.Unlock()
	}()
	w.Header().Set("Content-Type", "text/event-stream")
	rc := http.NewResponseController(w)
	t := time.NewTicker(10 * time.Second)
	defer t.Stop()
	for {
		if _, err := io.WriteString(w, ": here\n\n"); err != nil || rc.Flush() != nil {
			return
		}
		select {
		case <-t.C:
		case <-r.Context().Done():
			return
		case <-a.quit:
			return
		}
	}
}

// watchPages ends the program some time after the page is closed, but never during a job.
func (a *App) watchPages() {
	start, seen := time.Now(), false
	for {
		select {
		case <-a.quit:
			return
		case <-time.After(time.Second):
		}
		a.mu.Lock()
		seen = seen || a.pages > 0
		grace := pageGrace
		if a.bye {
			grace = byeGrace
		}
		idle := a.pages == 0 && (seen && time.Since(a.lastPage) > grace || !seen && time.Since(start) > startGrace)
		a.mu.Unlock()
		if idle && !a.working() {
			a.Quit()
			return
		}
	}
}

// Quit ends the program.
func (a *App) Quit() { a.quitOnce.Do(func() { close(a.quit) }) }
