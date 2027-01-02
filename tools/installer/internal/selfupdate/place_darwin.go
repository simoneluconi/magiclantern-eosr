package selfupdate

import (
	"fmt"
	"io/fs"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"syscall"

	"golang.org/x/sys/unix"
)

// locate finds the app this program is in: .../Name.app/Contents/MacOS/installer
func locate(self string) Place {
	if real, err := filepath.EvalSymlinks(self); err == nil {
		self = real
	}
	app := filepath.Dir(filepath.Dir(filepath.Dir(self)))
	inner, err := filepath.Rel(app, self)
	switch {
	case err != nil || !strings.HasSuffix(app, ".app") || filepath.Dir(inner) != "Contents/MacOS":
		return Place{err: fmt.Errorf("%w: it isn't an app", ErrPlace)}
	case strings.Contains(app, "/AppTranslocation/"):
		return Place{err: ErrMoved}
	}
	return Place{path: app, inner: inner}
}

func hide(string) {}

func oldName(_, stage string) string { return filepath.Join(stage, "old.app") }

// swap: the two folders change places in one step; then the old one gets its name. Not every disk can do it.
func swap(place, fresh, old string) error {
	if unix.RenamexNp(place, fresh, unix.RENAME_SWAP) != nil {
		return exchange(place, fresh, old)
	}
	err := os.Rename(fresh, old)
	if err != nil {
		unix.RenamexNp(place, fresh, unix.RENAME_SWAP)
	}
	return err
}

// likeOld: started with sudo, the new app must not become root's.
func likeOld(place, fresh string) {
	i, err := os.Stat(place)
	if err != nil || os.Getuid() != 0 {
		return
	}
	if s, ok := i.Sys().(*syscall.Stat_t); ok {
		filepath.WalkDir(fresh, func(p string, _ fs.DirEntry, err error) error {
			os.Lchown(p, int(s.Uid), int(s.Gid))
			return err
		})
	}
}

// command: by the system, as with a double click. Started directly, the new app would count as a part of the old one,
// also for the permissions the Mac gives. What we wrote ourselves has no mark of a download: no question comes.
// -W: "open" stays until the app ends, so that we hear of it.
func command(p Place, args []string) *exec.Cmd {
	return exec.Command("/usr/bin/open", append([]string{"-n", "-W", p.path, "--args"}, args...)...)
}
