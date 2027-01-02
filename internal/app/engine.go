package app

import (
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"runtime"
	"sync"
	"time"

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
	Prefs Prefs  `json:"prefs"`
	Cam   Cam    `json:"cam"`
	Live  Live   `json:"live"`
	Views int    `json:"views"` // programs that show the picture now, without the page itself
}

// Cam is the camera's own state.
type Cam struct {
	ML       string  `json:"ml"`
	FPS      float64 `json:"fps"`
	NTSC     bool    `json:"ntsc"`
	CanRate  bool    `json:"canRate"` // the frame rate can be chosen here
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
	Size    int  `json:"size"`
	Quality int  `json:"quality"`
	Fast    bool `json:"fast"`
	Servo   int  `json:"servo"` // 0 as the camera is set, 1 on, 2 off
	// the address for other programs stays the same
	Port int    `json:"port"`
	View string `json:"view"`
}

var sizes = [][2]int{{1920, 1080}, {2560, 1440}, {3840, 2160}}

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
}

func NewEngine(dir string) *Engine {
	e := &Engine{dir: dir, orders: make(chan order, 16), quit: make(chan struct{}), done: make(chan struct{}), log: func(string) {}}
	e.pics.cond = sync.NewCond(&e.pics.mu)
	if b, err := os.ReadFile(e.file()); err == nil {
		json.Unmarshal(b, &e.prefs)
	}
	if e.prefs.Size < 0 || e.prefs.Size >= len(sizes) {
		e.prefs.Size = 0
	}
	e.state = State{Step: StepConnect, Why: "none"}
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
}

func (e *Engine) update(f func(*State)) {
	e.mu.Lock()
	defer e.mu.Unlock()
	f(&e.state)
}

// Order takes a click of the page.
func (e *Engine) Order(what string, value int) bool {
	switch what {
	case "go", "size", "quality", "fast", "servo", "focus", "stop", "start", "enable", "allow":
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

// Quit gives the camera back and ends the engine.
func (e *Engine) Quit() {
	select {
	case <-e.quit:
	default:
		close(e.quit)
	}
	<-e.done
}

var errStop = errors.New("stop")

// Run works until Quit.
func (e *Engine) Run() {
	runtime.LockOSThread() // Windows wants its camera objects used by one thread
	defer close(e.done)
	stopped := false
	for {
		select {
		case <-e.quit:
			return
		default:
		}
		if stopped {
			e.show(StepStopped, "", false)
			select {
			case <-e.quit:
				return
			case o := <-e.orders:
				stopped = o.what != "start"
			}
			continue
		}
		cam, err := camera.Connect()
		if err != nil {
			why := "none"
			switch {
			case errors.Is(err, camera.ErrOther):
				why = "other"
			case errors.Is(err, camera.ErrPermission):
				why = "permission"
			case errors.Is(err, camera.ErrBusy):
				why = "busy"
			case !errors.Is(err, camera.ErrNone):
				why = "busy"
				e.log("connect: " + err.Error())
			}
			e.show(StepConnect, why, why == "permission" && camera.CanAllow())
			stopped = e.pause(time.Second, why)
			continue
		}
		e.log("camera found")
		s := session{e: e, cam: cam, was: time.Now()}
		err = s.run()
		cam.Close()
		e.pics.put(nil)
		e.update(func(s *State) { s.Live = Live{} })
		if stopped = errors.Is(err, errStop); !stopped && err != nil {
			e.log("camera lost: " + err.Error())
			e.show(StepConnect, "none", false)
			e.pause(300*time.Millisecond, "")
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
		if o.value >= 0 && o.value < len(sizes) {
			p.Size = o.value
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
	was    time.Time

	checked string // what is on the card when the module doesn't answer: "off", "old", "restart"
	isML    bool

	asked     prefsAsked
	rateAt    time.Time // the last request for another rate
	rateTries int
	focusAt   time.Time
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
				s.cam.Restore()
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

func (s *session) status() error {
	e := s.e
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
	s.st = st
	e.update(func(x *State) {
		x.Cam = Cam{ML: st.ML, FPS: st.FPS, NTSC: st.NTSC, CanRate: st.CanSet, Active: st.Active, Rec: st.Rec, Temp: st.Temp,
			Heat: st.Heat, Battery: st.Battery, Servo: st.Servo, Manual: st.Manual, FaceOnly: st.FaceOnly, USB: st.USB}
	})
	if !st.On && st.Refused == "" {
		if _, err := s.cam.Set(camera.SetOn, 1); err != nil {
			return err
		}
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
	switch {
	case !s.isML:
		return show(StepML, "none", false)
	case !s.module:
		return show(StepML, s.checked, s.checked == "off")
	case s.st.Refused != "":
		return show(StepML, "refused", false)
	case !s.st.Movie:
		return show(StepMovie, "", false)
	case s.st.Blocked == camera.WhyRaw:
		return show(StepSetting, "raw", false)
	case s.st.Blocked == camera.WhyOpenGate:
		return show(StepSetting, "opengate", false)
	case s.st.Blocked == camera.WhyDCI:
		return show(StepSetting, "dci", false)
	case s.st.Blocked == camera.WhyDigitalIS:
		return show(StepSetting, "digitalis", false)
	case !p.Chosen:
		return show(StepChoose, "", false)
	}
	if !s.remote {
		e.show(StepStarting, "", false)
		if s.cam.Remote() != nil {
			return StepStarting // the next operation says what is wrong
		}
		s.remote, s.changeAt, s.statsAt, s.liveAt = true, time.Now(), time.Now(), time.Now()
	}
	s.wishes(p)
	if b := s.st.Blocked; (b == camera.WhyNot4K || b == camera.WhyCrop) && s.st.LiveView &&
		(!s.st.CanSet && !s.st.Rec && time.Since(s.rateAt) > 4*time.Second || s.rateTries >= 3) {
		return show(StepSetting, map[int]string{camera.WhyNot4K: "size", camera.WhyCrop: "crop"}[b], false)
	}
	if time.Since(s.liveAt) > 3*time.Second || s.width == 0 {
		return show(StepStarting, "", false)
	}
	return show(StepLive, "", false)
}

// wishes brings the camera to the person's choices.
func (s *session) wishes(p Prefs) {
	a := &s.asked
	if s.st.Size != p.Size || !a.done {
		s.cam.Set(camera.SetSize, p.Size)
		s.changeAt = time.Now()
	}
	if s.st.Quality != p.Quality || !a.done {
		s.cam.Set(camera.SetQuality, p.Quality)
	}
	a.done = true
	s.st.Size, s.st.Quality = p.Size, p.Quality
	if p.Servo != 0 && !s.st.Manual && s.st.Servo != (p.Servo == 1) && a.servo != p.Servo {
		a.servo = p.Servo // once: on the camera it can be changed again
		s.cam.Set(camera.SetServo, 2-p.Servo)
	}
	// Canon's movie setting: 4K at the chosen rate
	right := s.st.Blocked == camera.WhyOK && (s.st.FPS > 30) == p.Fast
	if right {
		s.rateTries = 0
	} else if s.st.CanSet && s.st.LiveView && s.rateTries < 3 && time.Since(s.rateAt) > 4*time.Second {
		s.rateAt = time.Now()
		s.rateTries++
		v := 0
		if p.Fast {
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
	want := sizes[s.e.prefs.Size]
	s.e.mu.Unlock()
	// while the size changes, the last pictures of the old one and a mixed one still come
	if [2]int{w, h} != want && time.Since(s.changeAt) < 4*time.Second {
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
