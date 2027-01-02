package selfupdate

import (
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"

	"golang.org/x/sys/windows"
)

func locate(self string) Place { return Place{path: self} }

func hide(dir string) {
	if p, err := windows.UTF16PtrFromString(dir); err == nil {
		windows.SetFileAttributes(p, windows.FILE_ATTRIBUTE_HIDDEN)
	}
}

// oldName: next to the new one and with a clear name. If the computer stops exactly between the two renames, the user
// still finds a program to open.
func oldName(place, _ string) string {
	ext := filepath.Ext(place)
	stem := strings.TrimSuffix(place, ext) + oldMark
	for i := 2; ; i++ {
		name := stem + ")" + ext
		if i > 2 {
			name = fmt.Sprintf("%s %d)%s", stem, i-1, ext)
		}
		if _, err := os.Lstat(name); os.IsNotExist(err) || i > 20 {
			return name
		}
	}
}

// swap: a program that runs can't be overwritten or deleted on Windows, but it can be renamed.
func swap(place, fresh, old string) error { return exchange(place, fresh, old) }

func likeOld(string, string) {}

func command(p Place, args []string) *exec.Cmd {
	cmd := exec.Command(p.path, args...)
	cmd.SysProcAttr = &windows.SysProcAttr{CreationFlags: windows.CREATE_NEW_PROCESS_GROUP}
	return cmd
}
