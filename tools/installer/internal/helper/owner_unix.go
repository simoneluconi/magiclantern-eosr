//go:build !windows

package helper

import (
	"errors"
	"os"
	"syscall"
)

func checkOwner(dir *os.Root, owner int) error {
	if os.Geteuid() != 0 {
		return nil
	}
	st, err := dir.Stat(".")
	if err != nil {
		return err
	}
	sys, ok := st.Sys().(*syscall.Stat_t)
	if !ok || owner <= 0 || int(sys.Uid) != owner || st.Mode().Perm()&0o022 != 0 {
		return errors.New("the folder for the result doesn't belong to the user")
	}
	return nil
}

func giveTo(f *os.File, owner int) {
	if os.Geteuid() == 0 && owner > 0 {
		f.Chown(owner, -1)
	}
}
