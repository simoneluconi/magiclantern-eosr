// Package selfupdate puts a newer version of this program in the place of the one that runs, and can go back.
//
// The new one is written in a folder of its own next to the old one and has to start and say its version before
// anything is touched. Then the two change places in one step where the system can do it (Linux, and the Mac on its own
// disks), or with two renames. The old one is kept until the new one works.
package selfupdate

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"time"
)

var (
	// ErrPlace: the program can't be replaced where it is.
	ErrPlace = errors.New("this program can't be replaced")
	// ErrMoved: a Mac runs a program that was just downloaded from a hidden copy that can't be written.
	ErrMoved = fmt.Errorf("%w: the Mac runs it from a temporary place", ErrPlace)
)

const stagePrefix = ".magic-lantern-update-"

// Place is this program on the disk.
type Place struct {
	path  string // the file; on a Mac the folder of the app
	inner string // on a Mac, the program inside the app
	info  os.FileInfo
	err   error
}

// Here looks where this program is. To be called at the start: later the file may be another one.
func Here() Place {
	self, err := os.Executable()
	if err != nil {
		return Place{err: fmt.Errorf("%w: %v", ErrPlace, err)}
	}
	p := locate(self)
	if p.err == nil {
		if p.info, err = os.Stat(p.path); err != nil {
			p.err = fmt.Errorf("%w: %v", ErrPlace, err)
		}
	}
	return p
}

// Change is one replacement.
type Change struct {
	place Place
	note  string // where it's written what has to be cleaned up, also by the next start if this one is interrupted
	stage string
	fresh string // the new one, before it goes to its place
	old   string // the old one, after that
}

type note struct {
	Place, Stage, Old string
	Done              bool // the new one works: the old one is only rubbish
}

func (c *Change) write(done bool) error {
	b, _ := json.Marshal(note{c.place.path, c.stage, c.old, done})
	return os.WriteFile(c.note, b, 0o600)
}

// Prepare makes the folder for the new program, next to the old one: where that isn't possible, nothing else is.
func Prepare(p Place, noteFile string) (*Change, error) {
	if p.err != nil {
		return nil, p.err
	}
	now, err := os.Stat(p.path)
	if err != nil || !os.SameFile(now, p.info) {
		return nil, fmt.Errorf("%w: it was moved or changed since it started", ErrPlace)
	}
	stage, err := os.MkdirTemp(filepath.Dir(p.path), stagePrefix)
	if err != nil {
		return nil, fmt.Errorf("%w: %v", ErrPlace, err)
	}
	hide(stage)
	c := &Change{place: p, note: noteFile, stage: stage, fresh: filepath.Join(stage, filepath.Base(p.path)), old: oldName(p.path, stage)}
	if err := c.write(false); err != nil {
		os.Remove(stage)
		return nil, err
	}
	return c, nil
}

// Unpack writes the downloaded file in that folder and starts it once, only to ask its version.
func (c *Change) Unpack(data []byte) (version string, err error) {
	if err := unpack(data, c.fresh); err != nil {
		return "", err
	}
	likeOld(c.place.path, c.fresh)
	for try := 0; ; try++ {
		ctx, cancel := context.WithTimeout(context.Background(), time.Minute)
		out, err := exec.CommandContext(ctx, filepath.Join(c.fresh, c.place.inner), "--version").Output()
		cancel()
		if err == nil {
			return strings.TrimSpace(string(out)), nil
		}
		if try == 5 { // an antivirus may still be reading the file
			return "", fmt.Errorf("%w: the new one doesn't start: %v", ErrPlace, err)
		}
		time.Sleep(300 * time.Millisecond)
	}
}

// Swap puts the new one in the place of the old one. After an error the old one is where it was.
func (c *Change) Swap() error {
	if err := patiently(func() error { return swap(c.place.path, c.fresh, c.old) }); err != nil {
		return fmt.Errorf("%w: %v", ErrPlace, err)
	}
	return nil
}

// Back undoes Swap.
func (c *Change) Back() error {
	return patiently(func() error { return swap(c.place.path, c.old, c.fresh) })
}

// Start starts what is in the place now. ended gets an error if it ends, or can't start; stop is for when it isn't
// wanted any more, on a Mac only for what waits for it.
func (c *Change) Start(args ...string) (ended <-chan error, stop func()) {
	cmd := command(c.place, args)
	ch := make(chan error, 1)
	if err := cmd.Start(); err != nil {
		ch <- err
		return ch, func() {}
	}
	go func() { ch <- fmt.Errorf("it ended: %v", cmd.Wait()) }()
	return ch, func() { cmd.Process.Kill() }
}

// Drop removes what was prepared, when the old one stays.
func (c *Change) Drop() { Tidy(c.note, 3*time.Second) }

// Done: the new one works. The old one goes away with the next Tidy, when it has ended.
func (c *Change) Done() { c.write(true) }

// Tidy removes what an update, finished or interrupted, has left. On Windows that works only when the old program has
// ended: patience is how long to try.
func Tidy(noteFile string, patience time.Duration) {
	b, err := os.ReadFile(noteFile)
	if err != nil {
		return
	}
	var n note
	if json.Unmarshal(b, &n) == nil && strings.HasPrefix(filepath.Base(n.Stage), stagePrefix) {
		if _, err := os.Lstat(n.Place); err != nil && !n.Done {
			// stopped between two renames, or it couldn't go back: the old one is the only one there is
			if os.Rename(n.Old, n.Place) != nil {
				return
			}
		}
		self, _ := os.Executable()
		for end := time.Now().Add(patience); ; time.Sleep(300 * time.Millisecond) {
			err := os.RemoveAll(n.Stage)
			if filepath.Dir(n.Old) == filepath.Dir(n.Stage) && strings.Contains(filepath.Base(n.Old), oldMark) && n.Old != self {
				if e := os.Remove(n.Old); e != nil && !errors.Is(e, os.ErrNotExist) {
					err = e
				}
			}
			if err == nil {
				break
			}
			if time.Now().After(end) {
				return // the next start tries again
			}
		}
	}
	os.Remove(noteFile)
}

const oldMark = " (old"

// patiently repeats what another program, usually an antivirus, can stop for a moment.
func patiently(f func() error) (err error) {
	for range 10 {
		if err = f(); err == nil {
			return nil
		}
		time.Sleep(300 * time.Millisecond)
	}
	return err
}

// exchange is for where there is nothing better: two renames, and back if the second one fails.
func exchange(place, fresh, old string) error {
	if err := os.Rename(place, old); err != nil {
		return err
	}
	if err := os.Rename(fresh, place); err != nil {
		return errors.Join(err, os.Rename(old, place))
	}
	return nil
}

// writeFile writes a whole file and waits until it's really on the disk.
func writeFile(name string, b []byte, mode os.FileMode) error {
	f, err := os.OpenFile(name, os.O_WRONLY|os.O_CREATE|os.O_EXCL, mode)
	if err != nil {
		return err
	}
	_, err = f.Write(b)
	if err == nil {
		err = f.Chmod(mode) // whatever the umask
	}
	if err == nil {
		err = f.Sync()
	}
	return errors.Join(err, f.Close())
}
