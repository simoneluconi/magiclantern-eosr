package app

import (
	"context"
	"errors"
	"time"

	"mlinstaller/cameras"
	"mlinstaller/internal/mlfiles"
	"mlinstaller/project"
)

// newest is what we know about the newest release for one camera.
type newest struct {
	release *mlfiles.Release
	err     string
	asking
	tags map[string]string // commit -> release
	pkg  *mlfiles.Package  // downloaded
}

// asking keeps the questions to GitHub few.
type asking struct {
	busy bool
	next time.Time     // don't ask again before
	wait time.Duration // and wait longer after each failure
}

func (q *asking) failed(err error) {
	q.wait = min(max(2*q.wait, 5*time.Second), time.Minute)
	if errors.Is(err, mlfiles.ErrLimit) || errors.Is(err, mlfiles.ErrNoRelease) {
		q.wait = 10 * time.Minute // GitHub did answer: everyone behind this address shares 60 questions an hour
	}
	q.next = time.Now().Add(q.wait)
}

// ReleaseView is what the page knows about the newest version.
type ReleaseView struct {
	State   string `json:"state"` // "loading", "ok", "offline", "limit", "no-release", "local"
	Version string `json:"version"`
}

// of gives the state for a camera. Call it with a.mu locked.
func (a *App) of(p *cameras.Port) *newest {
	n := a.newest[p.ID]
	if n == nil {
		n = &newest{}
		a.newest[p.ID] = n
	}
	return n
}

func (a *App) askRelease(p *cameras.Port) {
	a.mu.Lock()
	defer a.mu.Unlock()
	n := a.of(p)
	if n.busy || n.release != nil || time.Now().Before(n.next) {
		return
	}
	n.busy = true
	// the same answer also says if there is a newer version of this program: one question for both
	both := p.GitHub() == project.This.Repo && a.wantProgram()
	a.program.busy = a.program.busy || both
	go func() {
		ctx, cancel := context.WithTimeout(context.Background(), 30*time.Second)
		defer cancel()
		j, err := mlfiles.Newest(ctx, p)
		if both {
			go func() {
				ctx, cancel := context.WithTimeout(context.Background(), 30*time.Second)
				defer cancel()
				a.lookForProgram(ctx, j, err)
			}()
		}
		var r mlfiles.Release
		if err == nil {
			r, err = j.For(ctx, p)
		}
		var tags map[string]string
		if err == nil {
			tags = mlfiles.Tags(ctx, p, r)
		}
		a.mu.Lock()
		defer a.mu.Unlock()
		n.busy = false
		switch {
		case err == nil:
			n.release, n.err, n.tags = &r, "", tags
			a.log.Printf("newest release for %s: %s", p.ID, r.Version)
			return
		case errors.Is(err, mlfiles.ErrLimit):
			n.err = "limit"
		case errors.Is(err, mlfiles.ErrNoRelease):
			n.err = "no-release"
		default:
			n.err = "offline"
		}
		n.failed(err)
		a.log.Printf("newest release for %s: %v", p.ID, err)
	}()
}

// Releases says what is the newest, for the cameras that matter now: the one the user chose, and those of the cards
// in the reader. GitHub isn't asked about the others.
func (a *App) Releases(chosen string, cards []CardView) map[string]ReleaseView {
	out := map[string]ReleaseView{}
	for _, p := range cameras.All {
		wanted := len(cameras.All) == 1 || p.ID == chosen
		for _, c := range cards {
			wanted = wanted || c.Port == p.ID
		}
		if wanted {
			a.askRelease(p)
			out[p.ID] = a.releaseView(p)
		}
	}
	return out
}

func (a *App) releaseView(p *cameras.Port) ReleaseView {
	a.mu.Lock()
	defer a.mu.Unlock()
	n := a.of(p)
	switch {
	case a.local != nil && a.local.Port == p:
		return ReleaseView{"local", a.local.Version}
	case n.release != nil:
		return ReleaseView{"ok", n.release.Version}
	case n.err != "":
		return ReleaseView{n.err, ""}
	}
	return ReleaseView{State: "loading"}
}

// useZip takes a zip chosen by the user. port is the camera it is wanted for, or "".
func (a *App) useZip(data []byte, port string) (string, error) {
	tags := map[string]string{}
	a.mu.Lock()
	for _, n := range a.newest {
		for c, v := range n.tags {
			tags[c] = v
		}
	}
	a.mu.Unlock()
	p, err := mlfiles.OpenPackage(data, tags)
	if err == nil && port != "" && p.Port.ID != port {
		err = mlfiles.ErrNotRelease
	}
	if err != nil {
		a.log.Printf("chosen zip: %v", err)
		return "", err
	}
	a.mu.Lock()
	a.local = p
	a.mu.Unlock()
	a.log.Printf("chosen zip: %s, release %q, commit %s", p.Port.ID, p.Version, p.Autoexec.Commit)
	return p.Version, nil
}

// release gives the files to install: the zip chosen by the user, or the newest release.
func (r *run) release() (*mlfiles.Package, error) {
	a := r.a
	a.mu.Lock()
	n := a.of(r.port)
	local, pkg, rel, tags := a.local, n.pkg, n.release, n.tags
	a.mu.Unlock()
	if local != nil && local.Port == r.port {
		return local, nil
	}
	if pkg != nil {
		return pkg, nil
	}
	if rel == nil {
		got, err := mlfiles.Latest(r.ctx, r.port)
		if err != nil {
			return nil, err
		}
		rel, tags = &got, mlfiles.Tags(r.ctx, r.port, got)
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
	if pkg.Port != r.port {
		return nil, mlfiles.ErrNotRelease // the name of the zip says one camera, its autoexec.bin another
	}
	pkg.Version = rel.Version
	a.mu.Lock()
	n.pkg, n.release, n.tags, n.err = pkg, rel, tags, ""
	a.mu.Unlock()
	return pkg, nil
}
