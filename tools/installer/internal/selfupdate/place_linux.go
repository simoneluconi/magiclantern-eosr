package selfupdate

import (
	"os"
	"os/exec"
	"path/filepath"
	"syscall"
)

func locate(self string) Place { return Place{path: self} }

func hide(string) {}

func oldName(_, stage string) string { return filepath.Join(stage, "old") }

// swap: the old one gets a second name, then the new one takes the first in one step. There is a whole program under
// that name at every moment.
func swap(place, fresh, old string) error {
	os.Remove(old)
	if os.Link(place, old) != nil { // not on every file system
		return exchange(place, fresh, old)
	}
	err := os.Rename(fresh, place)
	if d, e := os.Open(filepath.Dir(place)); e == nil {
		d.Sync()
		d.Close()
	}
	return err
}

// likeOld: started with sudo, the new file must not become root's.
func likeOld(place, fresh string) {
	if i, err := os.Stat(place); err == nil && os.Getuid() == 0 {
		if s, ok := i.Sys().(*syscall.Stat_t); ok {
			os.Lchown(fresh, int(s.Uid), int(s.Gid))
		}
	}
}

// command: in a session of its own, so that closing the terminal where the old one was started doesn't end it.
func command(p Place, args []string) *exec.Cmd {
	cmd := exec.Command(p.path, args...)
	cmd.SysProcAttr = &syscall.SysProcAttr{Setsid: true}
	return cmd
}
