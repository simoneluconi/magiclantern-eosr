// Package app is the program behind the page: the camera (engine.go) and a small web server, on this computer only.
package app

import (
	"context"
	"crypto/rand"
	"embed"
	"encoding/hex"
	"encoding/json"
	"fmt"
	"io"
	"io/fs"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
	"sync"
	"time"

	"mlwebcam/cameras"
	"mlwebcam/project"
)

//go:embed web
var webFiles embed.FS

// Folder is where the choices are kept, inside the person's settings folder.
var Folder = project.This.AppName()

const (
	firstPort  = 18490 // the same at every start, so that OBS finds the picture again
	ports      = 20
	pageGrace  = 3 * time.Minute  // without an open page: long enough for a browser that puts the tab to sleep
	byeGrace   = 6 * time.Second  // when the page said that it was closed: a reload comes back at once
	startGrace = 10 * time.Minute // for the first page to open
)

var pageSystem = runtime.GOOS // which texts the page shows

type App struct {
	Version string
	dir     string
	engine  *Engine
	log     *diary
	host    string
	token   string // of the page, new at every start
	view    string // of the picture for other programs, always the same
	moved   bool   // another program has our port: that address is another one this time
	server  *http.Server

	mu       sync.Mutex
	tickets  map[string]bool
	pages    int
	bye      bool
	lastPage time.Time
	quit     chan struct{}
	quitOnce sync.Once
}

func secret(n int) string {
	b := make([]byte, n)
	if _, err := rand.Read(b); err != nil {
		panic(err)
	}
	return hex.EncodeToString(b)
}

func New(version string) (*App, error) {
	base, err := os.UserConfigDir()
	if err != nil {
		return nil, err
	}
	return newApp(version, filepath.Join(base, Folder))
}

func newApp(version, dir string) (*App, error) {
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return nil, err
	}
	a := &App{Version: version, dir: dir, engine: NewEngine(dir), log: &diary{}, tickets: map[string]bool{}, quit: make(chan struct{})}
	a.engine.log = a.log.line
	a.log.line(project.This.AppName() + " " + version + " on " + runtime.GOOS + "/" + runtime.GOARCH)
	return a, nil
}

// Serve listens on this computer only and returns the address of the page. wait ends when the program should.
func (a *App) Serve() (url string, wait func(), err error) {
	e := a.engine
	e.mu.Lock()
	if len(e.prefs.View) != 16 {
		e.prefs.View = secret(8)
	}
	saved := e.prefs.Port
	e.mu.Unlock()
	if saved < firstPort || saved >= firstPort+ports {
		saved = 0
	}
	port := max(saved, firstPort)
	var l net.Listener
	for i := range ports {
		p := firstPort + (port-firstPort+i)%ports
		if l, err = net.Listen("tcp4", "127.0.0.1:"+strconv.Itoa(p)); err == nil {
			port = p
			break
		}
	}
	if err != nil {
		return "", nil, err
	}
	e.mu.Lock()
	if saved == 0 { // the address in OBS has it: once chosen it stays, also when it's taken this time
		e.prefs.Port = port
	}
	a.moved = saved != 0 && port != saved
	a.view = e.prefs.View
	e.mu.Unlock()
	e.save()
	a.token, a.host = secret(24), l.Addr().String()
	a.server = &http.Server{Handler: a.guard(a.routes()), ReadHeaderTimeout: 10 * time.Second}
	go a.server.Serve(l)
	go e.Run()
	url = "http://" + a.host + "/" + a.token + "/"
	os.WriteFile(a.pageFile(), []byte(url), 0o600) // see Running
	go a.watchPages()
	return url, func() {
		<-a.quit
		e.Quit() // gives the camera back; the page waits for it
		os.Remove(a.pageFile())
		ctx, cancel := context.WithTimeout(context.Background(), time.Second)
		defer cancel()
		a.server.Shutdown(ctx)
		a.server.Close()
	}, nil
}

func (a *App) pageFile() string { return filepath.Join(a.dir, "page.txt") }

// Alone makes sure that only this one runs: two would take the camera from each other. When another one is there it
// returns an address for its page, and "" if that one doesn't answer. The lock goes with the process.
func Alone() (url string, alone bool) {
	base, err := os.UserConfigDir()
	if err != nil {
		return "", true // New says what is wrong
	}
	return only(filepath.Join(base, Folder), 10*time.Second)
}

func only(dir string, patience time.Duration) (string, bool) {
	if os.MkdirAll(dir, 0o700) != nil {
		return "", true
	}
	for end := time.Now().Add(patience); ; time.Sleep(200 * time.Millisecond) {
		if lock(filepath.Join(dir, "lock")) {
			return "", true
		}
		if url := running(dir); url != "" { // maybe it has only just started, or is ending
			return url, false
		}
		if time.Now().After(end) {
			return "", false
		}
	}
}

func running(dir string) string {
	b, err := os.ReadFile((&App{dir: dir}).pageFile())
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
	// The file may be old, and another program may have that port now: only a ticket, and only at the same place
	at, ok := strings.CutPrefix(j.URL, "http://"+resp.Request.URL.Host+"/open/")
	if _, err := hex.DecodeString(at); !ok || err != nil || len(at) != 48 {
		return ""
	}
	return j.URL
}

// Ticket is an address that leads to the page until a page has opened. The browser is started with this one: the
// command line of a program can be read by other users of the same computer, and the real address must stay secret.
func (a *App) Ticket() string {
	t := secret(24)
	a.mu.Lock()
	a.tickets[t] = true
	a.bye, a.lastPage = false, time.Now() // somebody is coming
	a.mu.Unlock()
	return "http://" + a.host + "/open/" + t
}

// guard lets only two kinds of visitors in: our own page, with its secret in the address, and a program of this
// computer that was given the address of the picture. Never a request made by another web site: right host name (no
// DNS tricks), no foreign origin, and commands only with our header.
func (a *App) guard(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		h := w.Header()
		h.Set("Content-Security-Policy", "default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' data:; connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'")
		h.Set("Referrer-Policy", "no-referrer")
		h.Set("X-Content-Type-Options", "nosniff")
		h.Set("Cross-Origin-Resource-Policy", "same-origin")
		h.Set("Cache-Control", "no-store")
		origin, site := r.Header.Get("Origin"), r.Header.Get("Sec-Fetch-Site")
		refuse := func() { http.Error(w, "Not allowed", http.StatusForbidden) }
		if r.Host != a.host || origin != "" && origin != "http://"+a.host || site != "" && site != "same-origin" && site != "none" {
			refuse()
			return
		}
		if ticket, ok := strings.CutPrefix(r.URL.Path, "/open/"); ok && r.Method == "GET" {
			a.mu.Lock()
			ok := a.tickets[ticket]
			delete(a.tickets, ticket) // it was in a command line: good for one visit
			a.mu.Unlock()
			if ok {
				http.Redirect(w, r, "/"+a.token+"/", http.StatusSeeOther)
			} else {
				http.Error(w, "This address worked only once. Close this page and open Magic Lantern Webcam again.", http.StatusForbidden)
			}
			return
		}
		if rest, ok := strings.CutPrefix(r.URL.Path, "/camera-"+a.view); ok && r.Method == "GET" {
			switch rest {
			case "", "/":
				b, _ := webFiles.ReadFile("web/view.html")
				w.Header().Set("Content-Type", "text/html; charset=utf-8")
				io.WriteString(w, strings.ReplaceAll(string(b), "{here}", "/camera-"+a.view))
				return
			case "/on":
				if a.engine.pics.live() {
					io.WriteString(w, "1")
				} else {
					io.WriteString(w, "0")
				}
				return
			case "/view.js":
				a.file(w, "view.js", "text/javascript; charset=utf-8")
				return
			case "/view.css":
				a.file(w, "view.css", "text/css; charset=utf-8")
				return
			case "/picture":
				a.engine.pics.count(1)
				defer a.engine.pics.count(-1)
				a.stream(w, r, 0)
				return
			}
			http.NotFound(w, r)
			return
		}
		prefix := "/" + a.token + "/"
		if !strings.HasPrefix(r.URL.Path, prefix) || r.Method != "GET" && (r.Method != "POST" || r.Header.Get("X-Webcam") != "1") {
			refuse()
			return
		}
		http.StripPrefix(prefix[:len(prefix)-1], next).ServeHTTP(w, r)
		io.Copy(io.Discard, io.LimitReader(r.Body, 4096))
	})
}

func (a *App) file(w http.ResponseWriter, name, kind string) {
	b, _ := webFiles.ReadFile("web/" + name)
	w.Header().Set("Content-Type", kind)
	w.Write(b)
}

func send(w http.ResponseWriter, v any) {
	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(v)
}

func (a *App) routes() http.Handler {
	m := http.NewServeMux()
	web, _ := fs.Sub(webFiles, "web")
	m.Handle("GET /", http.FileServerFS(web))
	m.HandleFunc("GET /licences.txt", func(w http.ResponseWriter, r *http.Request) { a.file(w, "licences.txt", "text/plain; charset=utf-8") })
	m.HandleFunc("GET /picture", func(w http.ResponseWriter, r *http.Request) { a.stream(w, r, 15) })
	m.HandleFunc("GET /api/info", func(w http.ResponseWriter, r *http.Request) {
		send(w, map[string]any{"system": pageSystem, "version": a.Version, "address": "http://" + a.host + "/camera-" + a.view,
			"links": project.This.Links(), "moved": a.moved})
	})
	m.HandleFunc("GET /cameras/{port}/{file}", func(w http.ResponseWriter, r *http.Request) {
		b := cameras.File(r.PathValue("port"), r.PathValue("file"))
		if b == nil {
			http.NotFound(w, r)
			return
		}
		kind := "application/json"
		if strings.HasSuffix(r.PathValue("file"), ".svg") {
			kind = "image/svg+xml"
		}
		w.Header().Set("Content-Type", kind)
		w.Write(b)
	})
	m.HandleFunc("GET /api/ticket", func(w http.ResponseWriter, r *http.Request) { send(w, map[string]string{"url": a.Ticket()}) })
	m.HandleFunc("GET /api/state", func(w http.ResponseWriter, r *http.Request) { send(w, a.engine.State()) })
	m.HandleFunc("GET /api/log", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "text/plain; charset=utf-8")
		io.WriteString(w, a.log.String())
	})
	m.HandleFunc("POST /api/do", func(w http.ResponseWriter, r *http.Request) {
		var q struct {
			What  string
			Value int
		}
		if json.NewDecoder(io.LimitReader(r.Body, 1024)).Decode(&q) != nil || !a.engine.Order(q.What, q.Value) {
			http.Error(w, "bad request", http.StatusBadRequest)
			return
		}
		send(w, true)
	})
	m.HandleFunc("POST /api/quit", func(w http.ResponseWriter, r *http.Request) { send(w, true); a.Quit() })
	// the tab was closed: give the camera back soon
	m.HandleFunc("POST /api/bye", func(w http.ResponseWriter, r *http.Request) {
		a.mu.Lock()
		a.bye, a.lastPage = true, time.Now()
		a.mu.Unlock()
		send(w, true)
	})
	m.HandleFunc("GET /api/alive", a.alive)
	return m
}

// stream sends the pictures one after the other, each as it comes from the camera; most is the most in a second, 0 all.
func (a *App) stream(w http.ResponseWriter, r *http.Request, most int) {
	const edge = "picture"
	w.Header().Set("Content-Type", "multipart/x-mixed-replace; boundary="+edge)
	rc := http.NewResponseController(w)
	n := -1
	var last time.Time
	for {
		select {
		case <-r.Context().Done():
			return
		case <-a.quit:
			return
		default:
		}
		j, now := a.engine.pics.next(n)
		if j == nil {
			n = now
			continue
		}
		n = now
		if most > 0 && time.Since(last) < time.Second/time.Duration(most) {
			continue
		}
		last = time.Now()
		rc.SetWriteDeadline(time.Now().Add(10 * time.Second)) // a program that reads no more
		if _, err := fmt.Fprintf(w, "--%s\r\nContent-Type: image/jpeg\r\nContent-Length: %d\r\n\r\n", edge, len(j)); err != nil {
			return
		}
		if _, err := w.Write(j); err != nil {
			return
		}
		// Chrome shows a part when the next one begins: so its first line goes out at once, with this picture
		if _, err := io.WriteString(w, "\r\n"); err != nil || rc.Flush() != nil {
			return
		}
	}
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

// watchPages ends the program after the page is closed. A page that only fell asleep said nothing: then a program
// that still shows the picture keeps it going.
func (a *App) watchPages() {
	start, seen := time.Now(), false
	for {
		select {
		case <-a.quit:
			return
		case <-time.After(time.Second):
		}
		watched := a.engine.pics.outside() > 0
		a.mu.Lock()
		seen = seen || a.pages > 0
		if watched && !a.bye {
			a.lastPage = time.Now()
		}
		grace := pageGrace
		if a.bye {
			grace = byeGrace
		}
		idle := a.pages == 0 && (seen && time.Since(a.lastPage) > grace || !seen && time.Since(start) > startGrace)
		a.mu.Unlock()
		if idle {
			a.log.line("the page is closed")
			a.Quit()
			return
		}
	}
}

// Quit ends the program.
func (a *App) Quit() { a.quitOnce.Do(func() { close(a.quit) }) }

// diary is what the page shows under "For a question to us".
type diary struct {
	mu sync.Mutex
	b  []string
}

func (d *diary) line(s string) {
	d.mu.Lock()
	defer d.mu.Unlock()
	d.b = append(d.b, time.Now().Format("15:04:05 ")+s)
	if len(d.b) > 300 {
		d.b = d.b[len(d.b)-300:]
	}
}

func (d *diary) String() string {
	d.mu.Lock()
	defer d.mu.Unlock()
	return strings.Join(d.b, "\n")
}
