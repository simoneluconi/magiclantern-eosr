package app

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"runtime"
	"slices"
	"sync"
	"time"

	"mlwebcam/cameras"
	"mlwebcam/internal/camera"
)

// The engine keeps the camera going: it finds out by itself what is missing, tells the page, and goes on when it's
// there. Everything that touches the camera happens in its one goroutine.

// Steps, in the order in which the page shows them.
const (
	StepConnect  = "connect"
	StepML       = "ml"
	StepMovie    = "movie"
	StepChoose   = "choose"
	StepSetting  = "setting"
	StepStarting = "starting"
	StepLive     = "live"
	StepStopped  = "stopped"
)

// State is what the page shows.
type State struct {
	Step  string `json:"step"`
	Why   string `json:"why"`            // more about it, a key of the page's texts
	Busy  bool   `json:"busy,omitempty"` // a button's work is going on
	Can   bool   `json:"can,omitempty"`  // the program can do it with a button
	Text  string `json:"text,omitempty"` // what the camera says about it
	Port  string `json:"port"`           // whose drawings and texts to show: a folder of cameras/, or "" for none
	USBID string `json:"usbid"`          // the camera's USB product number
	Prefs Prefs  `json:"prefs"`
	Size  int    `json:"size"` // the chosen one of cam.sizes
	Cam   Cam    `json:"cam"`
	Live  Live   `json:"live"`
	Views int    `json:"views"` // programs that show the picture now, without the page itself
}

// Cam is the camera's own state.
type Cam struct {
	Name     string        `json:"name"`
	Sizes    []camera.Size `json:"sizes"`
	Rates    []float64     `json:"rates"`
	USB2     int           `json:"usb2"` // KB a second that USB 2 passes
	CanServo bool          `json:"canServo"`

	ML       string  `json:"ml"`
	FPS      float64 `json:"fps"`
	CanRate  bool    `json:"canRate"` // the frame rate can be chosen now
	Active   string  `json:"active"`
	Rec      bool    `json:"rec"`
	Temp     int     `json:"temp"`
	Heat     int     `json:"heat"`
	Battery  int     `json:"battery"`
	Servo    bool    `json:"servo"`
	Manual   bool    `json:"manual"`
	FaceOnly bool    `json:"faceOnly"`
	USB      int     `json:"usb"`
}

// Live is what arrives, over the last second.
type Live struct {
	FPS    float64 `json:"fps"`
	MB     float64 `json:"mb"` // a second
	KB     int     `json:"kb"` // a picture
	Worst  int     `json:"worst"`
	Width  int     `json:"width"`
	Height int     `json:"height"`
}

// Prefs are the person's choices, kept for the next time.
type Prefs struct {
	Chosen  bool `json:"chosen"`
	Width   int  `json:"width"` // of the picture; 0 the first of the camera's sizes
	Quality int  `json:"quality"`
	Fast    bool `json:"fast"`
	Servo   int  `json:"servo"` // 0 as the camera is set, 1 on, 2 off
	// the last camera, for the drawings before there is one
	Camera string `json:"camera"`
	// the address for other programs stays the same
	Port int    `json:"port"`
	View string `json:"view"`
}

// size finds the chosen picture among those of the camera.
func (p Prefs) size(list []camera.Size) int {
	return max(0, slices.IndexFunc(list, func(s camera.Size) bool { return s.W == p.Width }))
}

type order struct {
	what  string
	value int
}

type Engine struct {
	dir string

	mu    sync.Mutex
	state State
	prefs Prefs

	orders chan order
	quit   chan struct{}
	done   chan struct{}
	pics   hub
	log    func(string)

	beat time.Time // the engine's last sign of life, under mu
}

// A camera that answers no more holds the engine: Windows' driver has no time limit.
const noAnswer = 15 * time.Second

func (e *Engine) alive() {
	e.mu.Lock()
	e.beat = time.Now()
	e.mu.Unlock()
}

func NewEngine(dir string) *Engine {
	e := &Engine{dir: dir, orders: make(chan order, 16), quit: make(chan struct{}), done: make(chan struct{}), log: func(string) {}}
	e.pics.cond = sync.NewCond(&e.pics.mu)
	if b, err := os.ReadFile(e.file()); err == nil {
		json.Unmarshal(b, &e.prefs)
	}
	if cameras.ByPort(e.prefs.Camera) == nil {
		e.prefs.Camera = cameras.All[0].Port
	}
	camera.Prefer = cameras.Products()
	e.state = State{Step: StepConnect, Why: "none", Port: e.prefs.Camera}
	return e
}

func (e *Engine) file() string { return filepath.Join(e.dir, "choices.json") }

func (e *Engine) save() {
	e.mu.Lock()
	b, _ := json.MarshalIndent(e.prefs, "", "  ")
	e.mu.Unlock()
	os.WriteFile(e.file(), b, 0o600)
}

func (e *Engine) State() State {
	e.mu.Lock()
	defer e.mu.Unlock()
	s := e.state
	s.Prefs = e.prefs
	s.Size = e.prefs.size(s.Cam.Sizes)
	s.USBID = fmt.Sprintf("%04x", camera.Found)
	if !e.beat.IsZero() && time.Since(e.beat) > noAnswer && !s.Busy {
		s.Step, s.Why, s.Can = StepConnect, "noanswer", false
	}
	s.Views = e.pics.outside()
	return s
}

func (e *Engine) show(step, why string, can bool) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if e.state.Step != step || e.state.Why != why {
		e.log(step + " " + why)
	}
	e.state.Step, e.state.Why, e.state.Can = step, why, can
	if step == StepConnect && why != "other" {
		e.state.Port = e.prefs.Camera
	}
}

func (e *Engine) update(f func(*State)) {
	e.mu.Lock()
	defer e.mu.Unlock()
	f(&e.state)
}

// Order takes a click of the page.
func (e *Engine) Order(what string, value int) bool {
	switch what {
	case "go", "size", "quality", "fast", "servo", "focus", "stop", "start", "enable", "allow", "retry":
	default:
		return false
	}
	select {
	case e.orders <- order{what, value}:
		return true
	default:
		return false
	}
}

// Quit gives the camera back and ends the engine. Not for ever: with a camera that answers no more the program ends
// without it, and the module puts the person's settings back when it hears nothing.
func (e *Engine) Quit() {
	select {
	case <-e.quit:
	default:
		close(e.quit)
	}
	select {
	case <-e.done:
	case <-time.After(12 * time.Second):
		e.log("the camera doesn't answer, end without it")
	}
}

var errStop = errors.New("stop")

// Run works until Quit.
func (e *Engine) Run() {
	runtime.LockOSThread() // Windows wants its camera objects used by one thread
	defer close(e.done)
	stopped, stuck, back := false, 0, ""
	var lost []time.Time
	failed := "" // the last unknown error, for the log
	// shaky: the camera was lost three times within a minute
	shaky := func() bool { return len(lost) > 2 && time.Since(lost[len(lost)-3]) < time.Minute }
	for {
		select {
		case <-e.quit:
			return
		default:
		}
		e.alive()
		if stopped {
			e.show(StepStopped, back, false)
			select {
			case <-e.quit:
				return
			case o := <-e.orders:
				stopped = o.what != "start"
			case <-time.After(time.Second):
			}
			continue
		}
		cam, err := camera.Connect()
		if err != nil {
			why := "none"
			switch {
			case errors.Is(err, camera.ErrPermission):
				why = "permission"
			case errors.Is(err, camera.ErrStuck):
				if stuck++; stuck > 3 { // a driver needs a moment to start
					why = "stuck"
				}
			case errors.Is(err, camera.ErrBusy):
				why = "busy"
			case !errors.Is(err, camera.ErrNone):
				why = "error"
				e.update(func(s *State) { s.Text = err.Error() })
				if err.Error() != failed {
					failed = err.Error()
					e.log("connect: " + failed)
				}
			}
			if !errors.Is(err, camera.ErrStuck) {
				stuck = 0
			}
			if why == "none" && shaky() {
				why = "shaky"
			}
			e.show(StepConnect, why, why == "permission" && camera.CanAllow())
			stopped = e.pause(time.Second, why)
			continue
		}
		e.log("camera found")
		s := session{e: e, cam: cam}
		err = s.run()
		cam.Close()
		back = s.back
		e.pics.put(nil)
		e.update(func(s *State) { s.Live = Live{} })
		if stopped = errors.Is(err, errStop); !stopped && err != nil {
			e.log("camera lost: " + err.Error())
			lost = append(lost, time.Now())
			if shaky() {
				e.show(StepConnect, "shaky", false) // not on and off all the time: first a quiet moment
				stopped = e.pause(5*time.Second, "shaky")
			} else {
				e.show(StepConnect, "none", false)
				stopped = e.pause(300*time.Millisecond, "")
			}
		}
	}
}

// pause waits without a camera; clicks still count. true: stop
func (e *Engine) pause(d time.Duration, why string) bool {
	t := time.After(d)
	for {
		select {
		case <-e.quit:
			return false
		case <-t:
			return false
		case o := <-e.orders:
			switch o.what {
			case "stop":
				return true
			case "allow":
				if why == "permission" {
					e.update(func(s *State) { s.Busy = true })
					if err := camera.Allow(); err != nil {
						e.log("permission: " + err.Error())
					}
					e.update(func(s *State) { s.Busy = false })
				}
			default:
				e.choice(o)
			}
		}
	}
}

// choice keeps a choice. false: it isn't one
func (e *Engine) choice(o order) bool {
	e.mu.Lock()
	p := &e.prefs
	switch o.what {
	case "go":
		p.Chosen = true
	case "size":
		if s := e.state.Cam.Sizes; o.value >= 0 && o.value < len(s) {
			p.Width = s[o.value].W
		}
	case "quality":
		p.Quality = min(max(o.value, 0), 1)
	case "fast":
		p.Fast = o.value == 1
	case "servo":
		p.Servo = 2 - min(max(o.value, 0), 1)
	default:
		e.mu.Unlock()
		return false
	}
	e.mu.Unlock()
	e.save()
	return true
}

// ---- one connection

type session struct {
	e      *Engine
	cam    *camera.Camera
	st     camera.Status
	module bool
	remote bool // the live view for the computer is on

	back    string    // at the end: are the person's settings back (camera.Restored ...)
	on      bool      // the module was switched on by us: once, so that OFF on the camera lasts
	sawLive time.Time // the camera has a live view since
	dark    time.Time // ... or has none since
	startAt time.Time // the live view for the computer was asked for
	named   bool      // the camera was asked for its name
	unknown string    // the name of a camera that the program doesn't know

	checked string // what is on the card when the module doesn't answer: "off", "old", "restart"
	isML    bool

	asked     prefsAsked
	rateAt    time.Time // the last request for another rate
	rateTries int
	focusAt   time.Time
	turnedAt  time.Time // the dial is on movie since, and the camera isn't
	changeAt  time.Time // the last change of size: pictures of the old one are left out for a moment

	liveAt        time.Time // the last picture
	n, bytes      int
	worst         time.Duration
	statsAt       time.Time
	width, height int
}

type prefsAsked struct {
	size, quality, servo int
	done                 bool
}

func (s *session) run() (err error) {
	defer func() {
		if errors.Is(err, errStop) || err == nil {
			if s.remote {
				s.back = s.cam.Restore()
				s.cam.Local()
			}
		}
	}()
	e := s.e
	var statusAt, eventsAt, keepAt time.Time
	for {
		select {
		case <-e.quit:
			return nil
		default:
		}
		for len(e.orders) > 0 {
			if err := s.order(<-e.orders); err != nil {
				return err
			}
		}
		e.alive()
		now := time.Now()
		every := 500 * time.Millisecond
		if now.Sub(statusAt) >= every {
			statusAt = now
			if err := s.status(); err != nil {
				return err
			}
		}
		step := s.step()
		if !s.remote {
			time.Sleep(50 * time.Millisecond)
			continue
		}
		if now.Sub(eventsAt) > 2*time.Second {
			eventsAt = now
			if err := s.cam.Events(); err != nil {
				return err
			}
		}
		if now.Sub(keepAt) > time.Minute {
			keepAt = now
			if err := s.cam.KeepOn(); err != nil {
				return err
			}
		}
		if !s.focusAt.IsZero() && now.Sub(s.focusAt) > 2500*time.Millisecond {
			s.focusAt = time.Time{}
			if err := s.cam.FocusEnd(); err != nil {
				return err
			}
		}
		if step != StepLive && step != StepStarting {
			time.Sleep(50 * time.Millisecond)
			continue
		}
		if err := s.picture(); err != nil {
			return err
		}
		if d := now.Sub(s.statsAt); d >= time.Second {
			s.statsAt = now
			sec := d.Seconds()
			l := Live{FPS: float64(s.n) / sec, MB: float64(s.bytes) / 1e6 / sec, Worst: int(s.worst.Milliseconds()), Width: s.width, Height: s.height}
			if s.n > 0 {
				l.KB = s.bytes / s.n / 1000
			}
			if d < 3*time.Second {
				e.update(func(x *State) { x.Live = l })
			}
			s.n, s.bytes, s.worst = 0, 0, 0
		}
	}
}

// know takes the drawings and texts of the camera that is there; "" for one without its own.
func (s *session) know(port, name string) {
	e := s.e
	if cameras.ByPort(port) == nil {
		port = ""
	}
	e.mu.Lock()
	e.state.Port = port
	if name != "" {
		e.state.Cam.Name = name
	}
	changed := port != "" && e.prefs.Camera != port
	if changed {
		e.prefs.Camera = port
	}
	e.mu.Unlock()
	if changed {
		e.save()
	}
}

func (s *session) status() error {
	e := s.e
	if !s.named {
		s.named = true
		name, err := s.cam.Model()
		if err != nil {
			return err
		}
		e.log("it says: " + name)
		if c := cameras.ByModel(name); c != nil {
			s.know(c.Port, c.Name)
		} else if name != "" {
			s.unknown = name
			s.know("", name)
		}
	}
	if !s.isML {
		ok, err := s.cam.HasML()
		if err != nil {
			return err
		}
		if !ok {
			return nil
		}
		s.isML = true
	}
	st, ok, err := s.cam.Status()
	if err != nil {
		return err
	}
	s.module = ok
	if !ok {
		if s.checked == "" && !s.remote {
			s.checked = "old"
			if b, err := s.cam.Download("ML/MODULES/USBCAM.MO"); err != nil {
				return err
			} else if len(b) > 0 {
				s.checked = "off"
				if b, err := s.cam.Download("ML/SETTINGS/USBCAM.EN"); err != nil {
					return err
				} else if len(b) > 0 {
					s.checked = "restart"
				}
			}
		}
		return nil
	}
	if st.LiveView {
		if s.sawLive.IsZero() { // again: the first pictures have Canon's size
			s.sawLive, s.changeAt = time.Now(), time.Now()
		}
		s.dark = time.Time{}
	} else {
		if s.dark.IsZero() {
			s.dark = time.Now()
		}
		s.sawLive = time.Time{}
	}
	if st.Refused != "" && st.Refused != s.st.Refused {
		e.log("the module refuses: " + st.Refused)
	}
	s.st = st
	if !st.Supported {
		s.know("", st.Model)
		return nil
	}
	s.know(st.Port, st.Name)
	e.update(func(x *State) {
		x.Cam = Cam{Name: st.Name, Sizes: st.Sizes, Rates: st.Rates, USB2: st.USB2, CanServo: st.CanServo,
			ML: st.ML, FPS: st.FPS, CanRate: st.CanSet && len(st.Rates) > 1, Active: st.Active, Rec: st.Rec, Temp: st.Temp,
			Heat: st.Heat, Battery: st.Battery, Servo: st.Servo, Manual: st.Manual, FaceOnly: st.FaceOnly, USB: st.USB}
	})
	if st.On {
		s.on = true
	} else if st.Refused == "" && !s.on {
		s.on = true
		if _, err := s.cam.Set(camera.SetOn, 1); err != nil {
			return err
		}
		s.st.On = true // the next answer says it
	}
	return nil
}

// step finds out where we are, shows it, and does what can be done.
func (s *session) step() string {
	e := s.e
	e.mu.Lock()
	p := e.prefs
	e.mu.Unlock()
	show := func(step, why string, can bool) string { e.show(step, why, can); return step }
	size := s.st.Blocked == camera.BlockedSize || s.st.Blocked == camera.BlockedCrop
	e.update(func(x *State) { x.Text = s.st.Text })
	if s.st.Refused != "" {
		e.update(func(x *State) { x.Text = s.st.Refused })
	}
	switch {
	case s.module && !s.st.Supported, !s.module && s.unknown != "" && (!s.isML || s.checked != ""):
		return show(StepConnect, "other", false)
	case !s.isML:
		return show(StepML, "none", false)
	case !s.module:
		return show(StepML, s.checked, s.checked == "off")
	case s.st.Refused != "":
		if s.st.Restart {
			return show(StepML, "refused", false)
		}
		return show(StepML, "toomuch", false)
	case !s.st.On:
		return show(StepML, "switchedoff", false)
	case s.st.Blocked == camera.BlockedMovie:
		s.turnedAt = time.Time{}
		return show(StepMovie, "", false)
	case s.st.Blocked == camera.BlockedRestart:
		if s.turnedAt.IsZero() {
			s.turnedAt = time.Now()
		}
		if time.Since(s.turnedAt) > 4*time.Second { // it had the time to follow
			return show(StepMovie, "restart", false)
		}
		return show(StepMovie, "", false)
	case s.st.Blocked != "" && !size:
		return show(StepSetting, s.st.Blocked, false)
	case !p.Chosen:
		return show(StepChoose, "", false)
	}
	if !s.remote {
		e.show(StepStarting, "", false)
		if s.cam.Remote() != nil {
			return StepStarting // the next operation says what is wrong
		}
		s.remote, s.changeAt, s.statsAt, s.liveAt, s.startAt = true, time.Now(), time.Now(), time.Now(), time.Now()
	}
	s.wishes(p)
	if size && s.st.LiveView && (!s.st.CanSet && !s.st.Rec && time.Since(s.rateAt) > 4*time.Second || s.rateTries >= 3) {
		return show(StepSetting, s.st.Blocked, false)
	}
	if time.Since(s.liveAt) > 3*time.Second || s.width == 0 {
		switch {
		case !s.dark.IsZero() && time.Since(s.dark) > 4*time.Second && time.Since(s.startAt) > 6*time.Second:
			return show(StepStarting, "dark", false) // a menu, playback: pictures come by themselves after it
		case time.Since(s.liveAt) > 12*time.Second && s.dark.IsZero():
			return show(StepStarting, "nothing", false)
		}
		return show(StepStarting, "", false)
	}
	return show(StepLive, "", false)
}

// wishes brings the camera to the person's choices.
func (s *session) wishes(p Prefs) {
	a := &s.asked
	size := p.size(s.st.Sizes)
	if s.st.Size != size || !a.done {
		s.cam.Set(camera.SetSize, size)
		s.changeAt = time.Now()
	}
	if s.st.Quality != p.Quality || !a.done {
		s.cam.Set(camera.SetQuality, p.Quality)
	}
	a.done = true
	s.st.Size, s.st.Quality = size, p.Quality
	if p.Servo != 0 && s.st.CanServo && !s.st.Manual && s.st.Servo != (p.Servo == 1) && a.servo != p.Servo {
		a.servo = p.Servo // once: on the camera it can be changed again
		s.cam.Set(camera.SetServo, 2-p.Servo)
	}
	// Canon's movie setting: one that the larger picture works with, at the chosen rate
	fast := p.Fast && len(s.st.Rates) > 1
	if s.st.Blocked == "" && (len(s.st.Rates) < 2 || (s.st.FPS > (s.st.Rates[0]+s.st.Rates[1])/2) == fast) {
		s.rateTries = 0
	} else if s.st.CanSet && s.st.LiveView && s.rateTries < 3 && time.Since(s.rateAt) > 4*time.Second {
		s.rateAt = time.Now()
		s.rateTries++
		v := 0
		if fast {
			v = 1
		}
		s.cam.Set(camera.SetFast, v)
		s.changeAt = time.Now()
	}
}

func (s *session) picture() error {
	t := time.Now()
	j, err := s.cam.Frame()
	if err != nil {
		return err
	}
	if j == nil {
		time.Sleep(2 * time.Millisecond)
		return nil
	}
	w, h := camera.Dimensions(j)
	if w == 0 {
		return nil
	}
	s.worst = max(s.worst, time.Since(t))
	s.e.mu.Lock()
	want := s.st.Sizes[s.e.prefs.size(s.st.Sizes)]
	s.e.mu.Unlock()
	// while the size changes, the last pictures of the old one and a mixed one still come
	if (w != want.W || h != want.H) && time.Since(s.changeAt) < 4*time.Second {
		s.liveAt = time.Now()
		return nil
	}
	s.liveAt = time.Now()
	s.width, s.height = w, h
	s.n++
	s.bytes += len(j)
	s.e.pics.put(j)
	return nil
}

func (s *session) order(o order) error {
	switch o.what {
	case "stop":
		return errStop
	case "focus":
		if s.remote {
			s.focusAt = time.Now()
			return s.cam.Focus()
		}
	case "enable":
		if !s.module && s.checked == "off" && !s.remote {
			ok, err := s.cam.Upload("ML/SETTINGS/USBCAM.EN", []byte("Module enabled\n"))
			if err != nil {
				return err
			}
			if ok {
				s.checked = "restart"
			} else {
				s.checked = "byhand"
			}
		}
	case "retry":
		if s.module && (!s.st.On || s.st.Refused != "") {
			_, err := s.cam.Set(camera.SetOn, 1)
			s.st.On, s.st.Refused = true, ""
			return err
		}
	case "fast":
		s.rateTries, s.rateAt = 0, time.Time{}
		s.e.choice(o)
	case "servo":
		s.asked.servo = 0
		s.e.choice(o)
	default:
		s.e.choice(o)
	}
	return nil
}

// ---- the pictures, for everybody who shows them

type hub struct {
	mu      sync.Mutex
	cond    *sync.Cond
	picture []byte
	serial  int
	at      time.Time
	viewers int // outside the page
}

func (h *hub) put(j []byte) {
	h.mu.Lock()
	h.picture = j
	h.serial++
	h.at = time.Now()
	h.mu.Unlock()
	h.cond.Broadcast()
}

// next waits for a picture after the one with this number; nil now and then, when there is none.
func (h *hub) next(after int) ([]byte, int) {
	wake := time.AfterFunc(time.Second, h.cond.Broadcast)
	defer wake.Stop()
	h.mu.Lock()
	defer h.mu.Unlock()
	if h.serial == after {
		h.cond.Wait()
	}
	if h.serial == after {
		return nil, after
	}
	return h.picture, h.serial
}

// live says whether pictures are coming.
func (h *hub) live() bool {
	h.mu.Lock()
	defer h.mu.Unlock()
	return h.picture != nil && time.Since(h.at) < 3*time.Second
}

func (h *hub) count(d int) {
	h.mu.Lock()
	h.viewers += d
	h.mu.Unlock()
}

func (h *hub) outside() int {
	h.mu.Lock()
	defer h.mu.Unlock()
	return h.viewers
}
