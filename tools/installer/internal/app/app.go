// Package app is the program the user sees: a small web server for one page on this computer, and the jobs it runs.
package app

import (
	"context"
	"errors"
	"maps"
	"os"
	"path/filepath"
	"runtime"
	"slices"
	"sort"
	"strings"
	"sync"
	"syscall"
	"time"

	"mlinstaller/internal/bootsector"
	"mlinstaller/internal/cardfiles"
	"mlinstaller/internal/disk"
	"mlinstaller/internal/helper"
	"mlinstaller/internal/mlfiles"
	"mlinstaller/project"
)

// App holds everything the page can ask for.
type App struct {
	Version string
	log     Log
	dir     string // private folder of the user, for the helper's answers and the backups

	mu       sync.Mutex
	job      *Job
	lastJob  int
	release  *mlfiles.Release
	relErr   string
	relNext  time.Time     // don't ask GitHub again before
	relWait  time.Duration // and wait longer after each failure
	relBusy  bool
	tags     map[string]string
	pkg      *mlfiles.Package // downloaded
	local    *mlfiles.Package // a zip chosen by the user: used instead of the newest release
	ejected  map[string]bool
	flags    map[string]*bool     // raw look at the flags, once for each card
	mounting map[string]bool      // cards we have tried to open by ourselves
	odd      map[string]time.Time // cards with a wrong size, since when
	seen     map[string]bool      // cards whose files we have seen: if they go away, the user ejected the card
	cancel   context.CancelFunc   // of the running job, while it waits for the user

	listMu sync.Mutex
	list   []CardView
	listAt time.Time

	host     string
	tickets  map[string]bool // see Ticket
	pages    int
	lastPage time.Time
	bye      bool
	quit     chan struct{}
	quitOnce sync.Once
}

// New prepares the private folder and starts asking GitHub for the newest release.
func New(version string) (*App, error) {
	base, err := os.UserConfigDir()
	if err != nil {
		return nil, err
	}
	a := &App{Version: version, dir: filepath.Join(base, project.This.DataFolder), quit: make(chan struct{}),
		ejected: map[string]bool{}, flags: map[string]*bool{}, mounting: map[string]bool{}, seen: map[string]bool{}, odd: map[string]time.Time{},
		tickets: map[string]bool{}, lastPage: time.Now()}
	if err := os.MkdirAll(a.dir, 0o700); err != nil {
		return nil, err
	}
	os.Chmod(a.dir, 0o700)
	a.tidy()
	a.log.Printf("Card installer %s, %s", version, systemName())
	a.askRelease()
	return a, nil
}

// tidy keeps the last 20 backups and removes old answers of the helper.
func (a *App) tidy() {
	files, _ := filepath.Glob(filepath.Join(a.dir, "card-*"))
	sort.Strings(files) // the names start with the date
	for i, f := range files {
		if strings.HasSuffix(f, ".json") || i < len(files)-20 {
			os.Remove(f)
		}
	}
}

func (a *App) askRelease() {
	a.mu.Lock()
	defer a.mu.Unlock()
	if a.relBusy || a.release != nil || time.Now().Before(a.relNext) {
		return
	}
	a.relBusy = true
	go func() {
		ctx, cancel := context.WithTimeout(context.Background(), 30*time.Second)
		defer cancel()
		r, err := mlfiles.Latest(ctx)
		var tags map[string]string
		if err == nil {
			tags = mlfiles.Tags(ctx)
		}
		a.mu.Lock()
		defer a.mu.Unlock()
		a.relBusy = false
		switch {
		case err == nil:
			a.release, a.relErr, a.tags = &r, "", tags
			a.log.Printf("newest release: %s", r.Version)
		case errors.Is(err, mlfiles.ErrLimit):
			a.relErr = "limit"
		case errors.Is(err, mlfiles.ErrNoRelease):
			a.relErr = "no-release"
		default:
			a.relErr = "offline"
		}
		if err != nil {
			a.relWait = min(max(2*a.relWait, 5*time.Second), time.Minute)
			if a.relErr != "offline" { // GitHub did answer: everyone behind this address shares 60 questions an hour
				a.relWait = 10 * time.Minute
			}
			a.relNext = time.Now().Add(a.relWait)
			a.log.Printf("newest release: %v", err)
		}
	}()
}

// ReleaseView is what the page knows about the newest version.
type ReleaseView struct {
	State   string `json:"state"` // "loading", "ok", "offline", "limit", "no-release", "local"
	Version string `json:"version"`
}

func (a *App) releaseView() ReleaseView {
	a.askRelease()
	a.mu.Lock()
	defer a.mu.Unlock()
	switch {
	case a.local != nil:
		return ReleaseView{"local", a.local.Version}
	case a.release != nil:
		return ReleaseView{"ok", a.release.Version}
	case a.relErr != "":
		return ReleaseView{a.relErr, ""}
	}
	return ReleaseView{State: "loading"}
}

func (a *App) useZip(data []byte) (string, error) {
	a.mu.Lock()
	tags := a.tags
	a.mu.Unlock()
	p, err := mlfiles.OpenPackage(data, tags)
	if err != nil {
		a.log.Printf("chosen zip: %v", err)
		return "", err
	}
	a.mu.Lock()
	a.local = p
	a.mu.Unlock()
	a.log.Printf("chosen zip: release %q, commit %s", p.Version, p.Autoexec.Commit)
	return p.Version, nil
}

// CardView is a card as the page shows it.
type CardView struct {
	ID       string `json:"id"`
	Label    string `json:"label"`
	Size     int64  `json:"size"`
	FS       string `json:"fs"`
	Device   string `json:"device"`
	Refuse   string `json:"refuse"`       // why it can't be used at all
	Unlock   string `json:"refuseUnlock"` // why it can't be used to unlock the camera
	Kind     string `json:"kind"`
	Version  string `json:"version"`
	Built    string `json:"built"`
	Newest   bool   `json:"newest"`
	Bootflag string `json:"bootflag"`
	Script   bool   `json:"script"`
	Camera   bool   `json:"camera"` // has the folder a camera makes
	Empty    bool   `json:"empty"`
	Photos   int    `json:"photos"`
	Flags    string `json:"flags"`
}

func (a *App) view(c disk.Card) CardView {
	v := CardView{ID: c.ID(), Label: c.Label, Size: c.DiskSize, FS: c.FS, Device: c.Device, Refuse: c.Refuse(), Unlock: c.RefuseUnlock()}
	if v.Refuse != "" {
		return v
	}
	if c.Mount == "" {
		v.Refuse = "not-mounted"
		return v
	}
	s, err := cardfiles.Inspect(c.Mount)
	if err != nil {
		v.Refuse = "unreadable"
		if errors.Is(err, os.ErrPermission) {
			v.Refuse = "no-access"
		}
		return v
	}
	a.mu.Lock()
	defer a.mu.Unlock()
	both, known := a.flags[v.ID]
	if !known {
		if b, err := disk.ReadBoot(c, bootsector.AreaSize); err == nil {
			if in, err := bootsector.Parse(b); err == nil {
				on := in.Flags[bootsector.Bootdisk] && in.Flags[bootsector.EOSDevelop]
				both = &on
			}
		}
		a.flags[v.ID] = both
	}
	v.Kind, v.Bootflag, v.Script, v.Camera, v.Empty, v.Photos = string(s.Kind), s.Bootflag, s.Script, s.CameraFormat, s.Empty, s.Photos
	v.Flags = cardfiles.Flags(c, s, both)
	switch {
	case s.Kind == cardfiles.Plain && v.Flags == "on":
		v.Kind = string(cardfiles.Broken) // marked to start Magic Lantern, and nothing there: it freezes the camera
	case s.Kind == cardfiles.Ready && v.Flags != "on" && v.Flags != "likely":
		v.Kind = string(cardfiles.Unfinished) // all the files, but the camera wouldn't start them
	}
	if s.Autoexec.Whole {
		v.Version, v.Built = mlfiles.VersionOf(s.Autoexec.Commit, a.tags), s.Autoexec.Built
	}
	if a.release != nil {
		v.Newest = v.Version != "" && v.Version == a.release.Version && mlfiles.Published(s.Autoexec.Commit, v.Version, a.tags)
	}
	return v
}

// Cards lists the cards. While a job runs the last list is returned: the card is being worked on.
func (a *App) Cards() []CardView {
	a.listMu.Lock()
	defer a.listMu.Unlock()
	if a.working() || time.Since(a.listAt) < 900*time.Millisecond {
		return a.list
	}
	cards, err := disk.List()
	if err != nil {
		a.log.Printf("list of cards: %v", err)
	}
	here := map[string]bool{}
	list := []CardView{}
	for _, c := range cards {
		id := c.ID()
		here[id] = true
		a.mu.Lock()
		gone := a.ejected[id] || c.Mount == "" && a.seen[id] // by us, or by the user in the file manager
		tryMount := c.Mount == "" && c.Refuse() == "" && !gone && !a.mounting[id]
		if tryMount {
			a.mounting[id] = true
		}
		a.mu.Unlock()
		if gone || c.System {
			continue
		}
		if tryMount { // no desktop that mounts cards by itself
			if now, err := disk.Mount(c); err == nil {
				c = now
			}
		}
		if c.Mount != "" {
			a.mu.Lock()
			a.seen[id] = true
			a.mu.Unlock()
		}
		v := a.view(c)
		// Just put in, a card can have a wrong size for a moment (seen on Windows): don't refuse it at once
		if v.Refuse == disk.BadSize {
			a.mu.Lock()
			since, ok := a.odd[id]
			if !ok {
				since = time.Now()
				a.odd[id] = since
			}
			a.mu.Unlock()
			if time.Since(since) < 5*time.Second {
				continue
			}
		}
		list = append(list, v)
	}
	a.mu.Lock()
	gone := func(id string) bool { return !here[id] }
	maps.DeleteFunc(a.mounting, func(id string, _ bool) bool { return gone(id) })
	maps.DeleteFunc(a.seen, func(id string, _ bool) bool { return gone(id) })
	maps.DeleteFunc(a.odd, func(id string, _ time.Time) bool { return gone(id) })
	maps.DeleteFunc(a.flags, func(id string, _ *bool) bool { return gone(id) })
	a.mu.Unlock()
	if len(list) != len(a.list) {
		for _, v := range list {
			a.log.Printf("card: %s, %d MB, refuse %q, content %q, version %q, flags %s", v.FS, v.Size>>20, v.Refuse, v.Kind, v.Version, v.Flags)
		}
	}
	a.list, a.listAt = list, time.Now()
	return list
}

// Problem is an error for the page: Code names its texts.
type Problem struct {
	Code string `json:"code"`
	Need int64  `json:"need,omitempty"`
	Free int64  `json:"free,omitempty"`
}

func (p Problem) Error() string { return p.Code }

// Step is one line of the progress screen.
type Step struct {
	ID    string `json:"id"`
	State string `json:"state"` // "wait", "run", "ok"
}

// Job is a piece of work the page follows.
type Job struct {
	ID      int      `json:"id"`
	Type    string   `json:"type"`
	Card    string   `json:"card"`
	Was     string   `json:"was"` // what the card was before: a Kind
	Force   bool     `json:"force"`
	State   string   `json:"state"` // "run", "ok", "error"
	Steps   []Step   `json:"steps"`
	Percent int      `json:"percent"`
	Asking  bool     `json:"asking"`  // the system's permission window is open
	Command string   `json:"command"` // to be typed by the user, where there is no such window
	Problem *Problem `json:"problem"`
	Marked  bool     `json:"marked"`  // the flags were written or checked during this job
	Changed bool     `json:"changed"` // and they weren't right before
	Version string   `json:"version"`
	Written int      `json:"written"` // files changed
	Ejected bool     `json:"ejected"`
	Danger  bool     `json:"danger"` // this card may freeze the camera
}

func (a *App) working() bool {
	a.mu.Lock()
	defer a.mu.Unlock()
	return a.job != nil && a.job.State == "run"
}

// run is the state of a job while it works.
type run struct {
	a     *App
	j     *Job
	card  disk.Card
	held  *disk.Held
	ctx   context.Context
	flags string // what we know about the flags of the card, "" before looking
	files bool   // files of Magic Lantern may have been changed
}

// hold makes sure that the card at this place is still the one the user chose. Nothing is written before.
func (r *run) hold() error {
	r.letGo()
	c, err := disk.Again(r.card)
	if err != nil {
		return err
	}
	if c.Mount == "" {
		if c, err = disk.Mount(c); err != nil {
			return Problem{Code: "not-mounted"}
		}
	}
	held, err := disk.Hold(c)
	if err != nil {
		return err
	}
	r.card, r.held = c, held
	return nil
}

func (r *run) letGo() {
	if r.held != nil {
		r.held.Close()
		r.held = nil
	}
}

func (r *run) still() error {
	if r.held == nil {
		return disk.ErrNotFound
	}
	return r.held.Still()
}

func (r *run) set(f func(j *Job)) {
	r.a.mu.Lock()
	f(r.j)
	r.a.mu.Unlock()
}

func (r *run) step(id string) {
	r.a.log.Printf("step: %s", id)
	r.set(func(j *Job) {
		j.Percent = 0
		for i := range j.Steps {
			if j.Steps[i].State == "run" {
				j.Steps[i].State = "ok"
			}
			if j.Steps[i].ID == id {
				j.Steps[i].State = "run"
			}
		}
	})
}

// Start begins a job: "unlock" prepares the card that unlocks the camera, "install" brings a card to the release,
// whatever is on it now. force asks for the rights to check the flags even if they seem right.
func (a *App) Start(kind, card string, force bool) (int, error) {
	steps := map[string][]string{
		"unlock":  {"copy", "mark", "recheck", "eject"},
		"install": {"get", "copy", "check", "mark", "recheck", "eject"},
	}[kind]
	if steps == nil {
		return 0, errors.New("unknown job")
	}
	a.mu.Lock()
	if a.job != nil && a.job.State == "run" {
		a.mu.Unlock()
		return 0, errors.New("another job is running")
	}
	a.lastJob++
	j := &Job{ID: a.lastJob, Type: kind, Card: card, Force: force, State: "run"}
	for _, s := range steps {
		j.Steps = append(j.Steps, Step{s, "wait"})
	}
	ctx, cancel := context.WithCancel(context.Background())
	a.job, a.cancel = j, cancel
	a.mu.Unlock()
	a.log.Printf("job: %s", kind)

	go func() {
		defer cancel()
		r := &run{a: a, j: j, ctx: ctx}
		var err error
		if r.card, err = disk.ByID(card); err != nil {
			err = Problem{Code: "card-gone"}
		} else if kind == "unlock" {
			err = r.unlock()
		} else {
			err = r.install(force)
		}
		if err != nil {
			a.log.Printf("error: %v", err)
			p, danger := r.problem(err), r.danger()
			a.log.Printf("shown as: %s, danger %v", p.Code, danger)
			r.set(func(j *Job) { j.Problem, j.Danger = &p, danger })
		}
		r.letGo()
		a.listMu.Lock()
		a.listAt = time.Time{}
		a.listMu.Unlock()
		r.set(func(j *Job) {
			a.flags = map[string]*bool{}
			j.Asking, j.Command = false, ""
			if j.State = "ok"; err != nil {
				j.State = "error"
				return
			}
			for i := range j.Steps {
				j.Steps[i].State = "ok"
			}
		})
	}()
	return j.ID, nil
}

// problem turns an error into something that can be explained.
func (r *run) problem(err error) Problem {
	var p Problem
	var space cardfiles.ErrSpace
	if errors.As(err, &p) {
		return p
	}
	if _, gone := disk.Again(r.card); gone != nil && r.card.Device != "" {
		cards, _ := disk.List()
		if slices.ContainsFunc(cards, func(c disk.Card) bool {
			return c.Device == r.card.Device || c.Mount == r.card.Mount && c.Mount != ""
		}) {
			return Problem{Code: "card-changed"} // in the same place
		}
		return Problem{Code: "card-gone"}
	}
	windows := func(codes ...syscall.Errno) bool {
		return runtime.GOOS == "windows" && slices.ContainsFunc(codes, func(c syscall.Errno) bool { return errors.Is(err, c) })
	}
	full := errors.Is(err, syscall.ENOSPC) || windows(112, 39)
	switch {
	case errors.Is(err, disk.ErrChanged), errors.Is(err, disk.ErrNotFound):
		return Problem{Code: "card-gone"} // it's back already, but it was away
	case errors.Is(err, disk.ErrBusy):
		return Problem{Code: "busy"}
	case errors.As(err, &space):
		return Problem{"no-space", space.Need, space.Free}
	case full:
		return Problem{Code: "no-space"}
	case errors.Is(err, cardfiles.ErrOther):
		return Problem{Code: "other-camera"}
	case errors.Is(err, cardfiles.ErrCheck):
		return Problem{Code: "check-failed"}
	case errors.Is(err, mlfiles.ErrDamaged):
		return Problem{Code: "download-damaged"}
	case errors.Is(err, mlfiles.ErrLimit):
		return Problem{Code: "limit"}
	case errors.Is(err, mlfiles.ErrOffline):
		return Problem{Code: "offline"}
	case errors.Is(err, mlfiles.ErrNoRelease), errors.Is(err, mlfiles.ErrNotRelease), errors.Is(err, mlfiles.ErrNotZip):
		return Problem{Code: "no-release"}
	case errors.Is(err, syscall.EROFS), windows(19):
		return Problem{Code: "locked"}
	case errors.Is(err, os.ErrPermission):
		return Problem{Code: "no-access"}
	}
	return Problem{Code: "card-error"}
}

// danger: after an error, could this card stop the camera at power-on? That's a card marked to start Magic Lantern
// without a whole autoexec.bin.
func (r *run) danger() bool {
	if r.flags == "off" || r.j.Type != "install" {
		return false
	}
	if r.still() == nil || r.hold() == nil {
		if s, err := cardfiles.Inspect(r.card.Mount); err == nil {
			return s.Kind == cardfiles.Broken
		}
	}
	// it can't be looked at, and something on it was being changed, or still has to be repaired
	return r.files || r.j.Was == string(cardfiles.Broken)
}

// ready makes sure the card can be used and its files are visible.
func (r *run) ready() error {
	if reason := r.card.Refuse(); reason != "" {
		return Problem{Code: reason}
	}
	return r.hold()
}

// mark has the helper write the flags, and brings the files of the card back.
func (r *run) mark(set, clear []bootsector.Flag, autoexec string) error {
	r.step("mark")
	if err := r.still(); err != nil {
		return err
	}
	r.letGo() // the card is closed for a moment
	c := r.card
	q := helper.Request{Device: c.Device, FS: c.FS, Serial: c.Serial, Size: c.Size, Offset: c.Offset,
		Set: set, Clear: clear, Autoexec: autoexec, Dir: r.a.dir, Name: "card-" + time.Now().Format("20060102-150405")}
	res := helper.Do(r.ctx, q, helper.Hooks{
		Asking: func() { r.set(func(j *Job) { j.Asking = true }) },
		Manual: func(cmd string) { r.set(func(j *Job) { j.Asking, j.Command = false, cmd }) },
		Here:   func() bool { _, err := disk.Again(c); return err == nil },
	})
	r.set(func(j *Job) { j.Asking, j.Command = false, "" })
	r.a.log.Printf("first sectors: %s %s, written %v", res.Code, res.Detail, res.Sectors)
	back, mountErr := disk.Mount(c)
	if mountErr == nil {
		r.card = back
	}
	switch res.Code {
	case helper.OK, helper.Unchanged:
	case helper.Refused:
		return Problem{Code: res.Detail}
	case helper.NoAutoexec:
		return Problem{Code: "check-failed"}
	case helper.BadRequest:
		return Problem{Code: "card-error"}
	default:
		return Problem{Code: res.Code}
	}
	if mountErr != nil || r.hold() != nil {
		return Problem{Code: "not-back"}
	}
	r.set(func(j *Job) { j.Marked, j.Changed = true, res.Code == helper.OK })
	return nil
}

func (r *run) eject() {
	r.step("eject")
	id := r.card.ID()
	if err := r.still(); err != nil {
		r.a.log.Printf("eject: %v", err)
		return
	}
	r.letGo()
	if err := disk.Eject(r.card); err != nil {
		r.a.log.Printf("eject: %v", err)
		return
	}
	r.a.mu.Lock()
	r.a.ejected[id] = true
	r.a.mu.Unlock()
	r.set(func(j *Job) { j.Ejected = true })
	go r.a.untilTaken(id)
}

// untilTaken hides an ejected card that is still in the reader, until it is taken out or the system opens it
// again. The page can't be trusted with this: browsers slow down a page that nobody looks at.
func (a *App) untilTaken(id string) {
	for {
		select {
		case <-a.quit:
			return
		case <-time.After(700 * time.Millisecond):
		}
		if c, err := disk.ByID(id); errors.Is(err, disk.ErrNotFound) || err == nil && c.Mount != "" {
			a.mu.Lock()
			delete(a.ejected, id)
			delete(a.mounting, id)
			delete(a.seen, id)
			delete(a.flags, id)
			a.mu.Unlock()
			return
		}
	}
}

func (r *run) unlock() error {
	if err := r.ready(); err != nil {
		return err
	}
	if reason := r.card.RefuseUnlock(); reason != "" {
		return Problem{Code: reason}
	}
	r.step("copy")
	if err := cardfiles.WriteScript(r.card.Mount, r.still); err != nil {
		return err
	}
	// only SCRIPT: with the camera unlocked, a card marked to start Magic Lantern but without it stops the camera
	if err := r.mark([]bootsector.Flag{bootsector.Script}, []bootsector.Flag{bootsector.Bootdisk, bootsector.EOSDevelop}, ""); err != nil {
		return err
	}
	r.step("recheck")
	if !cardfiles.ScriptOK(r.card.Mount) {
		if err := cardfiles.WriteScript(r.card.Mount, r.still); err != nil {
			return err
		}
	}
	r.eject()
	return nil
}

// release gives the files to install: the zip chosen by the user, or the newest release.
func (r *run) release() (*mlfiles.Package, error) {
	a := r.a
	a.mu.Lock()
	local, pkg, rel, tags := a.local, a.pkg, a.release, a.tags
	a.mu.Unlock()
	if local != nil {
		return local, nil
	}
	if pkg != nil {
		return pkg, nil
	}
	if rel == nil {
		got, err := mlfiles.Latest(r.ctx)
		if err != nil {
			return nil, err
		}
		rel, tags = &got, mlfiles.Tags(r.ctx)
	}
	data, err := mlfiles.Download(r.ctx, *rel, func(done int64) {
		r.set(func(j *Job) { j.Percent = int(done * 100 / rel.Size) })
	})
	if err != nil {
		return nil, err
	}
	if pkg, err = mlfiles.OpenPackage(data, tags); err != nil {
		return nil, err
	}
	pkg.Version = rel.Version
	a.mu.Lock()
	a.pkg, a.release, a.tags, a.relErr = pkg, rel, tags, ""
	a.mu.Unlock()
	return pkg, nil
}

func (r *run) install(force bool) error {
	if err := r.ready(); err != nil {
		return err
	}
	before, err := cardfiles.Inspect(r.card.Mount)
	if err != nil {
		return err
	}
	a := r.a
	a.mu.Lock()
	known := a.flags[r.card.ID()]
	a.mu.Unlock()
	r.flags = cardfiles.Flags(r.card, before, known)
	r.set(func(j *Job) { j.Was = string(before.Kind) })

	r.step("get")
	pkg, err := r.release()
	if err != nil {
		return err
	}
	r.set(func(j *Job) { j.Version = pkg.Version })
	a.log.Printf("content %s, flags %s, release %s", before.Kind, r.flags, pkg.Version)

	// The download takes its time. Meanwhile the card may have been changed, or taken out and put back.
	if r.still() != nil {
		if !r.card.HasSerial() {
			return disk.ErrNotFound // nothing tells two such cards apart
		}
		if err := r.hold(); err != nil {
			return err
		}
	}
	r.step("copy")
	cp := &cardfiles.Copier{Root: r.card.Mount, Pkg: pkg, Still: r.still, Fault: fault, Progress: func(done, total int) {
		r.set(func(j *Job) { j.Percent = done * 100 / max(total, 1) })
	}}
	r.files = true
	res, err := cp.Run()
	a.log.Printf("files written %d, old modules removed %d", len(res.Written), len(res.Removed))
	r.set(func(j *Job) { j.Written = len(res.Written) })
	if err != nil {
		return err
	}
	r.step("check")
	script := before.Script || before.Bootflag != ""
	if force || script || r.flags == "off" || r.flags == "unknown" {
		// if the permission is refused now, the card must not look finished the next time
		if err := cp.NeedFlags(); err != nil {
			return err
		}
		if script {
			if err := cardfiles.RemoveScript(r.card.Mount, r.still); err != nil {
				return err
			}
		}
		if err := r.mark([]bootsector.Flag{bootsector.Bootdisk, bootsector.EOSDevelop}, []bootsector.Flag{bootsector.Script},
			pkg.Get(mlfiles.AutoexecName).SHA256); err != nil {
			return err
		}
		r.flags = "on"
	}
	// Once more, from the card itself: on Windows files copied just before the flags were lost once
	r.step("recheck")
	cp.Root = r.card.Mount
	bad, err := cp.Missing()
	if err == nil && len(bad) > 0 {
		a.log.Printf("%d files were lost, copied again", len(bad))
		_, err = cp.Run()
	}
	if err != nil {
		return err
	}
	serial := ""
	if r.flags == "on" && r.card.HasSerial() {
		serial = r.card.Serial
	}
	if err := cp.Complete(serial); err != nil {
		return err
	}
	r.eject()
	return nil
}

// Cancel stops a job that waits for the user to type a line. Nothing else can be stopped in the middle.
func (a *App) Cancel() bool {
	a.mu.Lock()
	defer a.mu.Unlock()
	if a.job == nil || a.job.State != "run" || a.job.Command == "" {
		return false
	}
	a.cancel()
	return true
}

var fault func(step string) error // tests only
