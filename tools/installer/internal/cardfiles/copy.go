package cardfiles

import (
	"bytes"
	"errors"
	"fmt"
	"os"
	"slices"
	"strings"

	"mlinstaller/cameras"
	"mlinstaller/internal/disk"
	"mlinstaller/internal/mlfiles"
)

// Copier puts a release on a card. At every moment the card has a whole autoexec.bin, if it had one before, and
// never one version of it with the modules of another: all new files are first written in a folder of their own and
// checked. Then the old symbol file goes, the modules and the rest are moved into place, then autoexec.bin, and the
// new symbol file last. Without a symbol file Magic Lantern starts and loads no modules (src/module.c), so a card
// pulled in the middle is always a safe one. The same code installs, updates, repairs and finishes what was
// interrupted.
type Copier struct {
	Root     string
	Pkg      *mlfiles.Package
	Progress func(done, total int)
	Still    func() error            // asked before every change: is the same card still there?
	Fault    func(step string) error // tests only: called before every change to the card
}

// Result says what changed.
type Result struct {
	Written, Removed []string
}

// ErrSpace: the card is too full.
type ErrSpace struct{ Need, Free int64 }

func (e ErrSpace) Error() string { return fmt.Sprintf("%d bytes needed, %d free", e.Need, e.Free) }

// ErrCheck: files on the card that don't match the release, even after writing them again.
var ErrCheck = errors.New("the files on the card don't match")

// ErrOther: the card belongs to another camera.
var ErrOther = errors.New("the card has Magic Lantern for another camera")

func (c *Copier) step(format string, a ...any) error {
	if c.Fault != nil {
		if err := c.Fault(fmt.Sprintf(format, a...)); err != nil {
			return err
		}
	}
	return c.still()
}

func (c *Copier) still() error {
	if c.Still != nil {
		return c.Still()
	}
	return nil
}

// the user's own folders: a file there is never replaced
func usersOwn(name string) bool {
	low := strings.ToLower(name)
	return strings.HasPrefix(low, "ml/settings/") || strings.HasPrefix(low, "ml/logs/")
}

// Missing returns the files of the release that are not on the card exactly as they should be. It reads the card,
// not the system's memory.
func (c *Copier) Missing() ([]mlfiles.File, error) {
	var bad []mlfiles.File
	for _, f := range c.Pkg.Files {
		p := path(c.Root, f.Name)
		st, err := os.Lstat(p)
		switch {
		case errors.Is(err, os.ErrNotExist):
			bad = append(bad, f)
			continue
		case err != nil:
			return nil, err
		case st.IsDir():
			return nil, fmt.Errorf("%s is a folder", f.Name)
		case usersOwn(f.Name):
			continue
		case st.Size() != int64(len(f.Data)):
			bad = append(bad, f)
			continue
		}
		b, err := disk.ReadFile(p)
		if err != nil && !exists(p) {
			return nil, err
		}
		if err != nil || !bytes.Equal(b, f.Data) { // an unreadable file is written again
			bad = append(bad, f)
		}
	}
	return bad, nil
}

// Stale returns the files in ML/modules that came from an older release of ours and would be loaded or looked up
// together with the new ones. Modules of the user are never in this list.
func (c *Copier) Stale() []string {
	list, _ := os.ReadDir(path(c.Root, "ML/modules"))
	var out []string
	for _, e := range list {
		ours := slices.ContainsFunc(cameras.All, func(p *cameras.Port) bool { return p.SameCamera(c.Pkg.Port) && p.Ours(e.Name()) })
		if name := "ML/modules/" + e.Name(); !e.IsDir() && ours && c.Pkg.Get(name) == nil {
			out = append(out, name)
		}
	}
	return out
}

func (c *Copier) space(files []mlfiles.File) error {
	free, cluster, err := disk.Free(c.Root)
	if err != nil {
		return err
	}
	need := int64(2 << 20) // folders, and room for the camera's own small files
	for _, f := range files {
		need += (int64(len(f.Data)) + cluster - 1) / cluster * cluster
	}
	need += 16 * cluster
	if free < need {
		return ErrSpace{need, free}
	}
	return nil
}

// Run brings the files of the card to the release. The card counts as unfinished until Complete.
func (c *Copier) Run() (Result, error) {
	var r Result
	s, err := Inspect(c.Root)
	if err != nil {
		return r, err
	}
	// the same camera with another firmware is fine: its card moves on together with it
	if s.Kind == Other || s.Kind != Plain && s.Port != nil && !s.Port.SameCamera(c.Pkg.Port) {
		return r, ErrOther
	}
	for try := 0; ; try++ {
		bad, err := c.Missing()
		if err != nil {
			return r, err
		}
		stale := c.Stale()
		if len(bad) == 0 && len(stale) == 0 {
			break
		}
		if try == 3 {
			return r, ErrCheck
		}
		if err := c.swapIn(bad, stale, s, &r); err != nil {
			return r, err
		}
	}
	return r, c.finish()
}

func (c *Copier) swapIn(bad []mlfiles.File, stale []string, s State, r *Result) error {
	stage, symbols := path(c.Root, stageName), c.Pkg.Port.Symbols
	// a symbol file that is already right next to an autoexec.bin that isn't: it must go and come back too
	has := func(name string) bool {
		return slices.ContainsFunc(bad, func(f mlfiles.File) bool { return f.Name == name })
	}
	if has(mlfiles.AutoexecName) && !has(symbols) {
		bad = append(bad, *c.Pkg.Get(symbols))
	}
	if err := c.still(); err != nil {
		return err
	}
	// what an interrupted run left is ours and worthless
	if err := patient(func() error { return os.RemoveAll(stage) }); err != nil {
		return err
	}
	if err := c.space(bad); err != nil {
		return err
	}
	if err := c.step("start"); err != nil {
		return err
	}
	if err := os.MkdirAll(stage, 0o777); err != nil {
		return err
	}
	if err := writeMarker(c.Root, marker{State: "updating", Port: c.Pkg.Port.ID, Version: c.Pkg.Version, FlagsOn: s.FlagsOn, NeedFlags: s.NeedFlags}); err != nil {
		return err
	}
	total, done := 0, 0
	for _, f := range bad {
		total += len(f.Data)
	}
	staged := func(i int) string { return path(stage, fmt.Sprintf("%04d.NEW", i)) }
	for i, f := range bad {
		if err := c.step("write %s", f.Name); err != nil {
			return err
		}
		if err := writeFile(staged(i), f.Data); err != nil {
			return err
		}
		if done += len(f.Data); c.Progress != nil {
			c.Progress(done, total)
		}
	}
	if err := disk.SyncVolume(c.Root); err != nil {
		return err
	}
	for i, f := range bad {
		b, err := disk.ReadFile(staged(i))
		if err != nil {
			return err
		}
		if !bytes.Equal(b, f.Data) {
			return ErrCheck
		}
	}
	move := func(i int) error {
		f := bad[i]
		if err := c.step("move %s", f.Name); err != nil {
			return err
		}
		to := path(c.Root, f.Name)
		if err := os.MkdirAll(path(c.Root, f.Name[:max(0, strings.LastIndex(f.Name, "/"))]), 0o777); err != nil {
			return err
		}
		if err := replace(staged(i), to); err != nil {
			return err
		}
		r.Written = append(r.Written, f.Name)
		return nil
	}
	if has(symbols) {
		for _, p := range cameras.All { // also the ones for another firmware of this camera
			if p != c.Pkg.Port && !exists(path(c.Root, p.Symbols)) {
				continue
			}
			if err := c.step("remove %s", p.Symbols); err != nil {
				return err
			}
			if err := remove(path(c.Root, p.Symbols)); err != nil {
				return err
			}
		}
		if err := disk.SyncVolume(c.Root); err != nil { // before anything else changes
			return err
		}
	}
	sym, auto := -1, -1
	for i, f := range bad {
		switch f.Name {
		case symbols:
			sym = i
		case mlfiles.AutoexecName:
			auto = i
		default:
			if err := move(i); err != nil {
				return err
			}
		}
	}
	for _, name := range stale {
		if err := c.step("remove %s", name); err != nil {
			return err
		}
		if err := remove(path(c.Root, name)); err != nil {
			return err
		}
		r.Removed = append(r.Removed, name)
	}
	if err := disk.SyncVolume(c.Root); err != nil {
		return err
	}
	for _, i := range []int{auto, sym} {
		if i >= 0 {
			if err := move(i); err != nil {
				return err
			}
			if err := disk.SyncVolume(c.Root); err != nil {
				return err
			}
		}
	}
	return nil
}

func (c *Copier) finish() error {
	if err := c.step("finish"); err != nil {
		return err
	}
	if err := patient(func() error { return os.RemoveAll(path(c.Root, stageName)) }); err != nil {
		return err
	}
	return disk.SyncVolume(c.Root)
}

// NeedFlags remembers on the card that its flags still have to be written. Until Complete it's an unfinished card.
func (c *Copier) NeedFlags() error {
	m, _ := readMarker(c.Root)
	m.State, m.Port, m.Version, m.NeedFlags, m.FlagsOn = "updating", c.Pkg.Port.ID, c.Pkg.Version, true, ""
	return c.mark(m)
}

// Complete is the last thing: the files are right, and so are the flags. serial, if given, says for which file system
// the flags were verified, so that the next update doesn't have to ask for administrator rights to look at them.
func (c *Copier) Complete(serial string) error {
	m, ok := readMarker(c.Root)
	want := marker{About: m.About, State: "complete", Port: c.Pkg.Port.ID, Version: c.Pkg.Version, FlagsOn: m.FlagsOn}
	if serial != "" {
		want.FlagsOn = serial
	}
	if ok && m == want {
		return nil
	}
	return c.mark(want)
}

func (c *Copier) mark(m marker) error {
	if err := c.step("note"); err != nil {
		return err
	}
	if err := writeMarker(c.Root, m); err != nil {
		return err
	}
	return disk.SyncVolume(c.Root)
}
