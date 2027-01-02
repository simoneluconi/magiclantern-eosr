//go:build fakecam

package app

import (
	"bytes"
	"encoding/json"
	"io"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

// go test -tags fakecam ./...   : the whole program with the pretend camera of internal/camera/fake.go

type rig struct {
	t    *testing.T
	a    *App
	url  string
	fake string
	end  chan bool
}

func start(t *testing.T, state map[string]any) *rig {
	r := &rig{t: t, fake: filepath.Join(t.TempDir(), "fake.json"), end: make(chan bool)}
	t.Setenv("WEBCAM_FAKE", r.fake)
	r.set(state)
	r.again(t.TempDir())
	return r
}

func (r *rig) again(dir string) {
	a, err := newApp("1.2.3", dir)
	if err != nil {
		r.t.Fatal(err)
	}
	url, wait, err := a.Serve()
	if err != nil {
		r.t.Fatal(err)
	}
	r.a, r.url, r.end = a, url, make(chan bool)
	end := r.end
	go func() { wait(); close(end) }()
	r.t.Cleanup(r.stop)
}

func (r *rig) stop() {
	r.a.Quit()
	select {
	case <-r.end:
	case <-time.After(15 * time.Second):
		r.t.Error("the program doesn't end")
	}
}

func (r *rig) set(state map[string]any) {
	b, _ := json.Marshal(state)
	tmp := r.fake + ".new"
	os.WriteFile(tmp, b, 0o600)
	if err := os.Rename(tmp, r.fake); err != nil {
		os.WriteFile(r.fake, b, 0o600)
	}
}

func (r *rig) did() string { b, _ := os.ReadFile(r.fake + ".did"); return string(b) }

func (r *rig) do(what string, value int) {
	r.t.Helper()
	b, _ := json.Marshal(map[string]any{"what": what, "value": value})
	q, _ := http.NewRequest("POST", r.url+"api/do", bytes.NewReader(b))
	q.Header.Set("X-Webcam", "1")
	resp, err := http.DefaultClient.Do(q)
	if err != nil {
		r.t.Fatal(err)
	}
	resp.Body.Close()
	if resp.StatusCode != 200 {
		r.t.Fatal(what, resp.Status)
	}
}

func (r *rig) at(step, why string) State {
	r.t.Helper()
	var s State
	for end := time.Now().Add(12 * time.Second); time.Now().Before(end); time.Sleep(30 * time.Millisecond) {
		if s = r.a.engine.State(); s.Step == step && s.Why == why {
			return s
		}
	}
	r.t.Fatalf("waited for %s %s, at %s %s\n%s\n%s", step, why, s.Step, s.Why, r.a.log, r.did())
	return s
}

func (r *rig) until(what string, f func() bool) {
	r.t.Helper()
	for end := time.Now().Add(12 * time.Second); time.Now().Before(end); time.Sleep(30 * time.Millisecond) {
		if f() {
			return
		}
	}
	r.t.Fatalf("waited for %s\n%s\n%+v", what, r.did(), r.a.engine.State())
}

type m = map[string]any

func ready(status m) m { return m{"ML": true, "Module": true, "Status": status} }

func TestWayToThePicture(t *testing.T) {
	r := start(t, m{"Open": "none"})
	r.at(StepConnect, "none")
	r.set(m{"Open": "busy"})
	r.at(StepConnect, "busy")
	r.set(m{})
	r.at(StepML, "none")
	r.set(m{"ML": true, "Files": m{"ML/MODULES/USBCAM.MO": "x"}})
	if s := r.at(StepML, "off"); !s.Can {
		t.Fatal("no button")
	}
	r.do("enable", 0)
	r.at(StepML, "restart")
	if !strings.Contains(r.did(), `upload ML/SETTINGS/USBCAM.EN "Module enabled\n"`) {
		t.Fatal(r.did())
	}
	r.set(m{"Open": "none"})
	r.at(StepConnect, "none")
	r.set(ready(m{"blocked": "movie", "on": "0"}))
	r.at(StepMovie, "")
	r.until("the module on", func() bool { return strings.Contains(r.did(), "set 1 1") })
	r.set(ready(m{"blocked": "raw"}))
	r.at(StepSetting, "raw")
	r.set(ready(nil))
	r.at(StepChoose, "")
	if strings.Contains(r.did(), "remote") {
		t.Fatal("started without the person")
	}
	r.do("go", 0)
	r.at(StepLive, "")
	r.until("1080p", func() bool { l := r.a.engine.State().Live; return l.Width == 1920 && l.FPS > 15 })
}

func TestTroubles(t *testing.T) {
	r := start(t, m{"Open": "stuck"}) // Windows' driver gave up
	r.at(StepConnect, "stuck")
	r.set(ready(m{"blocked": "restart"})) // the dial was turned, and the camera didn't follow
	r.at(StepMovie, "")
	r.at(StepMovie, "restart")
	r.set(ready(m{"blocked": "movie"}))
	r.at(StepMovie, "")
	for range 3 { // in and out
		r.set(m{"Open": "none"})
		r.until("lost", func() bool { return r.a.engine.State().Step == StepConnect })
		r.set(ready(nil))
		r.until("found or a quiet moment", func() bool { s := r.a.engine.State(); return s.Step == StepChoose || s.Why == "shaky" })
	}
	r.at(StepConnect, "shaky")
	r.at(StepChoose, "") // it goes on by itself
}

func TestStrangeError(t *testing.T) {
	r := start(t, m{"Open": "strange"})
	if s := r.at(StepConnect, "error"); s.Text != "the moon is in the way" {
		t.Fatal(s.Text)
	}
	time.Sleep(2200 * time.Millisecond)
	if n := strings.Count(r.a.log.String(), "the moon"); n != 1 {
		t.Fatal("in the log", n, "times")
	}
}

func TestNoAnswer(t *testing.T) { // the page says it, and the program ends all the same
	r := live(t, nil)
	s := ready(nil)
	s["Hang"] = true
	r.set(s)
	time.Sleep(noAnswer + 2*time.Second)
	r.at(StepConnect, "noanswer")
	began := time.Now()
	r.a.Quit()
	select {
	case <-r.end:
	case <-time.After(14 * time.Second):
		t.Fatal("it doesn't end")
	}
	t.Log("ended after", time.Since(began))
}

func TestNoLiveView(t *testing.T) { // a menu or playback on the camera: no frozen picture, and back by itself
	r := live(t, nil)
	r.set(ready(m{"lv": "0"}))
	r.at(StepStarting, "dark")
	if r.a.engine.pics.live() {
		t.Fatal("a frozen picture")
	}
	r.set(ready(nil))
	r.at(StepLive, "")
}

func TestStartNotForEver(t *testing.T) {
	r := start(t, ready(m{"lv": "0"}))
	r.at(StepChoose, "")
	r.do("go", 0)
	r.at(StepStarting, "")
	r.at(StepStarting, "dark")
}

func TestOffOnTheCamera(t *testing.T) {
	r := live(t, m{"on": "0"})
	n := strings.Count(r.did(), "set 1 1")
	if n != 1 {
		t.Fatal("switched on", n, "times")
	}
	s := ready(nil)
	s["Off"] = true
	r.set(s)
	r.at(StepML, "switchedoff")
	time.Sleep(1500 * time.Millisecond)
	if strings.Count(r.did(), "set 1 1") != 1 {
		t.Fatal("switched on again without the person")
	}
	r.do("retry", 0)
	r.at(StepLive, "")
}

func TestRefused(t *testing.T) {
	r := start(t, ready(m{"refused": "Too many ML features on"}))
	if s := r.at(StepML, "toomuch"); s.Text != "Too many ML features on" || !strings.Contains(r.a.log.String(), s.Text) {
		t.Fatal(s.Text, r.a.log)
	}
	r.do("retry", 0)
	r.at(StepChoose, "")
	r.set(m{"Open": "none"})
	r.at(StepConnect, "none")
	r.set(ready(m{"refused": "Low memory: restart the camera", "restart": "1"}))
	r.at(StepML, "refused")
}

func TestStopWhileRecording(t *testing.T) { // the person's setting can't come back before the clip ends
	r := live(t, nil)
	r.do("fast", 1)
	r.until("50", func() bool { return r.a.engine.State().Cam.FPS == 50 })
	r.set(ready(m{"rec": "1"}))
	r.do("stop", 0)
	r.at(StepStopped, "rec")
}

func TestPort(t *testing.T) { // another program has our port once: that time only
	r := start(t, m{"Open": "none"})
	dir, first := r.a.dir, r.a.host
	r.stop()
	l, err := net.Listen("tcp4", first)
	if err != nil {
		t.Skip(err)
	}
	r.again(dir)
	if r.a.host == first || !r.a.moved {
		t.Fatal(r.a.host, r.a.moved)
	}
	r.stop()
	l.Close()
	r.again(dir)
	if r.a.host != first || r.a.moved {
		t.Fatal("the address for OBS is another one now:", r.a.host)
	}
}

func TestAlone(t *testing.T) {
	r := start(t, m{"Open": "none"})
	dir := r.a.dir
	if _, alone := only(dir, 0); !alone {
		t.Fatal("the first one isn't alone")
	}
	if url, alone := only(dir, time.Second); alone || !strings.Contains(url, "/open/") { // the lock is kept by this process
		t.Fatal(url, alone)
	}
}

func TestTicketOnce(t *testing.T) {
	r := start(t, m{"Open": "none"})
	u := r.a.Ticket()
	for i, want := range []int{200, 403} {
		resp, err := http.Get(u)
		if err != nil || resp.StatusCode != want {
			t.Fatal(i, err, resp.StatusCode)
		}
		resp.Body.Close()
	}
}

func TestOldMagicLantern(t *testing.T) {
	r := start(t, m{"ML": true})
	r.at(StepML, "old")
}

func TestOtherCameras(t *testing.T) {
	// one that nobody knows, without Magic Lantern
	r := start(t, m{"Name": "Canon EOS X9"})
	if s := r.at(StepConnect, "other"); s.Port != "" || s.Cam.Name != "Canon EOS X9" {
		t.Fatal(s)
	}
	// with Magic Lantern, but its module has nothing for this camera
	r.set(m{"Open": "none"})
	r.at(StepConnect, "none")
	r.set(m{"Name": "Canon EOS X9", "ML": true, "Module": true, "Status": m{"supported": "0", "model": "Canon EOS X9", "sizes": ""}})
	r.at(StepConnect, "other")
	// one that the module knows and this program doesn't: it works, with what the module says
	r.set(m{"Open": "none"})
	r.at(StepConnect, "none")
	r.set(m{"Name": "Canon EOS X9", "ML": true, "Module": true, "Status": m{"port": "X9.100", "name": "EOS X9",
		"sizes": "1600x900:300:200,3200x1800:900:600", "rates": "2500", "servo": "-1"}})
	s := r.at(StepChoose, "")
	if s.Port != "" || s.Cam.Name != "EOS X9" || len(s.Cam.Sizes) != 2 || s.Cam.CanServo || s.Cam.CanRate {
		t.Fatal(s)
	}
	r.do("size", 1)
	r.do("fast", 1) // not one of its choices
	r.do("go", 0)
	r.at(StepLive, "")
	r.until("its large picture", func() bool { return r.a.engine.State().Live.Width == 3200 })
	if strings.Contains(r.did(), "set 4 1") || strings.Contains(r.did(), "set 5") {
		t.Fatal(r.did())
	}
	// a word of the module that the program doesn't know
	r.set(m{"ML": true, "Module": true, "Status": m{"blocked": "somethingelse", "blockedtext": "Close the lid."}})
	if s := r.at(StepSetting, "somethingelse"); s.Text != "Close the lid." {
		t.Fatal(s)
	}
}

func TestCameraFiles(t *testing.T) {
	r := start(t, m{"Open": "none"})
	if s := r.a.engine.State(); s.Port == "" {
		t.Fatal("no drawings before the first camera")
	}
	for path, want := range map[string]int{"cameras/R6.190/camera.svg": 200, "cameras/R6.190/dial.svg": 200, "cameras/R6.190/texts.en.json": 200,
		"cameras/R6.190/camera.json": 404, "cameras/X9.100/camera.svg": 404} {
		resp, err := http.Get(r.url + path)
		if err != nil {
			t.Fatal(err)
		}
		resp.Body.Close()
		if resp.StatusCode != want {
			t.Error(path, resp.Status)
		}
	}
}

func live(t *testing.T, status m) *rig {
	r := start(t, ready(status))
	r.at(StepChoose, "")
	r.do("go", 0)
	r.at(StepLive, "")
	return r
}

func TestChoices(t *testing.T) {
	r := live(t, nil)
	r.do("size", 2)
	r.do("quality", 1)
	r.do("fast", 1)
	r.until("4K at 50", func() bool { s := r.a.engine.State(); return s.Live.Width == 3840 && s.Cam.FPS == 50 })
	r.do("servo", 0)
	r.until("the focus off", func() bool { return !r.a.engine.State().Cam.Servo })
	r.do("focus", 0)
	r.until("one focus and its end", func() bool { return strings.Contains(r.did(), "focus\n") && strings.Contains(r.did(), "focus end") })
	// the next time everything is as it was chosen, without a question
	dir := r.a.dir
	view := r.a.view
	r.stop()
	os.Remove(r.fake + ".did")
	r.again(dir)
	r.at(StepLive, "")
	r.until("the same choices", func() bool { s := r.a.engine.State(); return s.Live.Width == 3840 && s.Cam.FPS == 50 && !s.Cam.Servo })
	if r.a.view != view {
		t.Fatal("another address for OBS")
	}
}

func TestStopGivesTheCameraBack(t *testing.T) {
	r := live(t, nil)
	r.do("fast", 1)
	r.until("50", func() bool { return r.a.engine.State().Cam.FPS == 50 })
	r.do("stop", 0)
	r.at(StepStopped, "")
	d := r.did()
	a, b, c, e := strings.Index(d, "set 6 0"), strings.Index(d, "the user's setting is back"), strings.Index(d, "prop d1b0 1"), strings.LastIndex(d, "close")
	if a < 0 || b < a || c < b || e < c {
		t.Fatal(d)
	}
	r.do("start", 0)
	r.at(StepLive, "")
	r.stop()
	if !strings.HasSuffix(strings.TrimSpace(r.did()), "close") || strings.Count(r.did(), "prop d1b0 1") != 2 {
		t.Fatal(r.did())
	}
}

func TestCableOutAndBack(t *testing.T) {
	r := live(t, nil)
	r.set(m{"Open": "none"})
	r.at(StepConnect, "none")
	if r.a.engine.pics.live() {
		t.Fatal("a frozen picture")
	}
	r.set(ready(nil))
	r.at(StepLive, "")
	r.set(ready(m{"blocked": "movie"}))
	r.at(StepMovie, "")
	r.set(ready(nil))
	r.at(StepLive, "")
}

func TestSettingWeDontChange(t *testing.T) { // the user's movie setting couldn't be put back: theirs to change
	r := start(t, ready(m{"blocked": "size", "setok": "0", "fps": "10000"}))
	r.at(StepChoose, "")
	r.do("go", 0)
	r.at(StepSetting, "size")
	if strings.Contains(r.did(), "set 4") {
		t.Fatal(r.did())
	}
}

func TestStream(t *testing.T) {
	r := live(t, nil)
	host := strings.TrimSuffix(r.url, "/"+r.a.token+"/")
	view := host + "/camera-" + r.a.view
	get := func(url string, head ...string) (int, string) {
		q, _ := http.NewRequest("GET", url, nil)
		for i := 0; i < len(head); i += 2 {
			if head[i] == "Host" {
				q.Host = head[i+1]
			} else {
				q.Header.Set(head[i], head[i+1])
			}
		}
		resp, err := http.DefaultClient.Do(q)
		if err != nil {
			t.Fatal(err)
		}
		defer resp.Body.Close()
		b, _ := io.ReadAll(io.LimitReader(resp.Body, 1<<16))
		return resp.StatusCode, string(b)
	}
	if c, b := get(view); c != 200 || !strings.Contains(b, `src="/camera-`+r.a.view+`/view.js"`) {
		t.Fatal(c, b)
	}
	if c, b := get(view + "/on"); c != 200 || b != "1" {
		t.Fatal(c, b)
	}
	if c, b := get(view + "/picture"); c != 200 || !strings.HasPrefix(b, "--picture\r\nContent-Type: image/jpeg\r\nContent-Length: ") {
		t.Fatal(c, b[:80])
	}
	port := strings.TrimPrefix(host, "http://127.0.0.1")
	for what, h := range map[string][]string{
		"another site":              {"Sec-Fetch-Site", "cross-site"},
		"another site's script":     {"Origin", "https://evil.example"},
		"a name for this computer":  {"Host", "evil.example" + port},
		"a page on another port":    {"Origin", "http://127.0.0.1:1"},
		"the same site, other port": {"Sec-Fetch-Site", "same-site"},
	} {
		for _, u := range []string{view, view + "/picture", r.url, r.url + "api/state"} {
			if c, _ := get(u, h...); c != 403 {
				t.Errorf("%s got %d from %s", what, c, u)
			}
		}
	}
	if c, _ := get(host + "/camera-0000000000000000/picture"); c != 403 {
		t.Error("a wrong address works", c)
	}
	if c, _ := get(host + "/wrong/api/state"); c != 403 {
		t.Error("a wrong secret works", c)
	}
	resp, err := http.Post(r.url+"api/do", "application/json", strings.NewReader(`{"what":"stop"}`))
	if err != nil || resp.StatusCode != 403 {
		t.Error("a command without our header", err, resp.StatusCode)
	}
	if !strings.HasPrefix(r.a.host, "127.0.0.1:") {
		t.Error("listens on", r.a.host)
	}
}

func TestOpenedTwice(t *testing.T) {
	r := live(t, nil)
	u := running(r.a.dir)
	if !strings.HasPrefix(u, "http://"+r.a.host+"/open/") {
		t.Fatal(u)
	}
	resp, err := http.Get(u)
	if err != nil || resp.StatusCode != 200 || resp.Request.URL.String() != r.url {
		t.Fatal(err, resp.Request.URL)
	}
	dir := r.a.dir
	r.stop()
	if running(dir) != "" {
		t.Fatal("found after the end")
	}
}

func TestPageClosed(t *testing.T) {
	r := live(t, nil)
	r.a.mu.Lock()
	r.a.bye, r.a.lastPage = true, time.Now().Add(-byeGrace)
	r.a.mu.Unlock()
	// the page must have been seen once
	resp, err := http.Get(r.url + "api/alive")
	if err != nil {
		t.Fatal(err)
	}
	time.Sleep(1200 * time.Millisecond)
	resp.Body.Close()
	time.Sleep(200 * time.Millisecond)
	q, _ := http.NewRequest("POST", r.url+"api/bye", strings.NewReader("{}"))
	q.Header.Set("X-Webcam", "1")
	http.DefaultClient.Do(q)
	select {
	case <-r.end:
	case <-time.After(byeGrace + 10*time.Second):
		t.Fatal("still running")
	}
	if !strings.Contains(r.did(), "prop d1b0 1") {
		t.Fatal("the camera wasn't given back\n" + r.did())
	}
}
