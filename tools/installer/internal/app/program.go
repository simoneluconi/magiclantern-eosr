package app

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"os"
	"path/filepath"
	"regexp"
	"runtime"
	"time"

	"mlinstaller/cameras"
	"mlinstaller/internal/mlfiles"
	"mlinstaller/internal/selfupdate"
	"mlinstaller/project"
)

// The program updates itself. It looks in the newest release of its own project, without ever making the user wait or
// showing an error of this search. On a click the new one is downloaded, put in place and started, and it takes over the
// address of the page: the page in the browser only has to load again. Until the new one has answered there, the
// old one stays and can go back.

// program is what we know about a newer version of this program.
type program struct {
	asking
	known bool // GitHub has answered
	newer *mlfiles.Program
}

var updates = true // false in a test build that isn't testing this

// asset is the published file for this system, "" if there is none.
func asset() string {
	if runtime.GOARCH != "amd64" && runtime.GOOS != "darwin" || !updates {
		return ""
	}
	return project.This.Asset(runtime.GOOS)
}

// askProgram looks for a newer version of this program, if that's not known yet.
func (a *App) askProgram() {
	a.mu.Lock()
	defer a.mu.Unlock()
	if !a.wantProgram() {
		return
	}
	a.program.busy = true
	go func() {
		ctx, cancel := context.WithTimeout(context.Background(), 30*time.Second)
		defer cancel()
		j, err := mlfiles.Newest(ctx, &cameras.Port{})
		a.lookForProgram(ctx, j, err)
	}()
}

// wantProgram: call it with a.mu locked.
func (a *App) wantProgram() bool {
	return !a.program.known && !a.program.busy && !time.Now().Before(a.program.next)
}

// lookForProgram goes on from the answer of GitHub about the newest release.
func (a *App) lookForProgram(ctx context.Context, j mlfiles.Listing, err error) {
	var newer *mlfiles.Program
	if err == nil {
		newer = j.ProgramFor(ctx, a.Version, asset())
	}
	a.mu.Lock()
	defer a.mu.Unlock()
	a.program.busy = false
	if err != nil {
		a.program.failed(err)
		return
	}
	a.program.known, a.program.newer = true, newer
	if newer != nil {
		a.log.Printf("newer version of this program: %s", newer.Version)
	}
}

// NewerProgram is the version the page can offer, or "".
func (a *App) NewerProgram() string {
	a.askProgram()
	a.mu.Lock()
	defer a.mu.Unlock()
	if a.program.newer == nil {
		return ""
	}
	return a.program.newer.Version
}

// errNotNewer: the file in the release is the version that runs already.
var errNotNewer = errors.New("not newer")

// UpdateProgram starts the job that replaces this program. Like every job it's the only one.
func (a *App) UpdateProgram() (int, error) {
	a.mu.Lock()
	newer := a.program.newer
	a.mu.Unlock()
	if newer == nil {
		return 0, errors.New("no newer version")
	}
	j, _, cancel, err := a.begin(Job{Type: "program", Version: newer.Version}, "get", "place", "start")
	if err != nil {
		return 0, err
	}
	a.log.Printf("job: update this program to %s", newer.Version)
	go func() {
		defer cancel()
		r := &run{a: a, j: j}
		err := r.replaceProgram(newer)
		if err == nil {
			return // the new one is there, this one ends
		}
		a.log.Printf("program not updated: %v", err)
		r.set(func(j *Job) {
			if errors.Is(err, errNotNewer) {
				a.program.newer = nil
				j.State = "ok"
				return
			}
			p := Problem{Code: "update-download"}
			switch {
			case errors.Is(err, selfupdate.ErrMoved):
				p.Code = "update-moved"
			case errors.Is(err, errPlace):
				p.Code = "update-place"
			}
			j.State, j.Problem = "error", &p
		})
	}()
	return j.ID, nil
}

var errPlace = selfupdate.ErrPlace

func (r *run) replaceProgram(newer *mlfiles.Program) (err error) {
	a := r.a
	c, err := selfupdate.Prepare(a.place, filepath.Join(a.dir, "update.json"))
	if err != nil {
		return err
	}
	defer func() {
		if err != nil {
			c.Drop()
		}
	}()
	r.step("get")
	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Minute)
	defer cancel()
	data, err := mlfiles.DownloadProgram(ctx, newer, func(percent int) { r.set(func(j *Job) { j.Percent = percent }) })
	if err != nil {
		return err
	}
	r.step("place")
	version, err := c.Unpack(data)
	if err != nil {
		return fmt.Errorf("%w: %w", errPlace, err)
	}
	if !mlfiles.Newer(version, a.Version) {
		return fmt.Errorf("%w: %q", errNotNewer, version)
	}
	if err := c.Swap(); err != nil {
		return err
	}
	r.step("start")
	if err := a.handOver(c, version); err != nil {
		if e := c.Back(); e != nil {
			return fmt.Errorf("%w: %v; going back: %v", errPlace, err, e)
		}
		return fmt.Errorf("%w: %v", errPlace, err)
	}
	return nil
}

// ---- from the old program to the new one

const (
	startLimit = time.Minute      // for the new one to start: the system may look at a new program first
	bindLimit  = 15 * time.Second // then for the new one to listen
	askLimit   = 20 * time.Second // and for the old one to get an answer from it: longer
)

// handoff is the address of the page, in the private folder of the user: the command line can be read by others.
type handoff struct{ Host, Token string }

func (a *App) handoffFile() string { return filepath.Join(a.dir, "handoff.json") }
func (a *App) readyFile() string   { return filepath.Join(a.dir, "handoff.ready") }

// handOver starts the new program and gives it the address of the page. After an error this one is listening again.
func (a *App) handOver(c *selfupdate.Change, version string) error {
	b, _ := json.Marshal(handoff{a.host, a.token})
	os.Remove(a.readyFile())
	if err := os.WriteFile(a.handoffFile(), b, 0o600); err != nil {
		return err
	}
	over := func() { os.Remove(a.readyFile()); os.Remove(a.handoffFile()) } // the new one waits for this
	defer over()
	ended, stop := c.Start(AfterUpdate)
	here := func(limit time.Duration, ready func() bool) error {
		for end := time.Now().Add(limit); time.Now().Before(end); {
			if ready() {
				return nil
			}
			select {
			case err := <-ended:
				return err
			case <-time.After(50 * time.Millisecond):
			}
		}
		return errors.New("the new one doesn't answer")
	}
	err := here(startLimit, func() bool { _, err := os.Stat(a.readyFile()); return err == nil })
	if err != nil {
		stop()
		return err
	}
	a.stopListening()
	err = here(askLimit, func() bool { return answers(a.host, a.token) == version })
	if err != nil {
		stop()
		over()
		// if the address isn't free, the new one has it and is only slow
		if patient(5*time.Second, func() bool { return a.listen(a.host) == nil }) {
			return err
		}
	}
	a.log.Printf("the new program goes on")
	if runtime.GOOS == "darwin" {
		stop() // the new one is on its own now
	}
	c.Done()
	over() // before the end of this program
	a.handed.Store(true)
	a.Quit()
	return nil
}

func patient(limit time.Duration, f func() bool) bool {
	for end := time.Now().Add(limit); !f(); time.Sleep(100 * time.Millisecond) {
		if time.Now().After(end) {
			return false
		}
	}
	return true
}

// answers is the version of the program at an address, "" if there is none.
func answers(host, token string) string {
	resp, err := (&http.Client{Timeout: 2 * time.Second, Transport: &http.Transport{DisableKeepAlives: true}}).Get("http://" + host + "/" + token + "/api/info")
	if err != nil {
		return ""
	}
	defer resp.Body.Close()
	var j struct{ Version string }
	if json.NewDecoder(io.LimitReader(resp.Body, 1<<20)).Decode(&j) != nil {
		return ""
	}
	return j.Version
}

// AfterUpdate is the argument with which the old program starts the new one.
const AfterUpdate = "--after-update"

var (
	reHost  = regexp.MustCompile(`^127\.0\.0\.1:[0-9]{1,5}$`)
	reToken = regexp.MustCompile(`^[0-9a-f]{48}$`)
)

// TakeOver goes on at the address of the old program, whose page is open in the browser. ok is false if no old program
// is waiting for that: then it's a start like any other.
func (a *App) TakeOver() (wait func(), ok bool, err error) {
	b, err := os.ReadFile(a.handoffFile())
	var h handoff
	if err != nil || json.Unmarshal(b, &h) != nil || !reHost.MatchString(h.Host) || !reToken.MatchString(h.Token) {
		return nil, false, nil
	}
	if err := failAt("takeover start"); err != nil {
		return nil, true, err
	}
	waiting := func() bool { _, err := os.Stat(a.handoffFile()); return err == nil }
	if err := os.WriteFile(a.readyFile(), nil, 0o600); err != nil {
		return nil, true, err
	}
	if err := failAt("takeover listen"); err != nil {
		return nil, true, err
	}
	for end := time.Now().Add(startLimit + bindLimit); ; time.Sleep(50 * time.Millisecond) {
		if !waiting() || time.Now().After(end) {
			return nil, true, errors.New("the old program has gone on")
		}
		if _, wait, err = a.serve(h.Host, h.Token); err == nil {
			break
		}
	}
	a.log.Printf("started by the update of this program")
	go func() {
		if !patient(startLimit, func() bool { return !waiting() }) { // the old one ended badly
			os.Remove(a.handoffFile())
		}
		selfupdate.Tidy(filepath.Join(a.dir, "update.json"), 30*time.Second)
	}()
	return wait, true, nil
}

func failAt(step string) error { // tests only
	if fault == nil {
		return nil
	}
	return fault(step)
}

// TidyUpdate removes what an interrupted update has left. Only for a start that isn't part of an update.
func (a *App) TidyUpdate() {
	os.Remove(a.handoffFile())
	os.Remove(a.readyFile())
	selfupdate.Tidy(filepath.Join(a.dir, "update.json"), 0)
}
