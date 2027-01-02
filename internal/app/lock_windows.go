package app

import "golang.org/x/sys/windows"

// lock takes the file for this process; false when another one has it.
func lock(file string) bool {
	p, err := windows.UTF16PtrFromString(file)
	if err != nil {
		return true
	}
	_, err = windows.CreateFile(p, windows.GENERIC_WRITE, 0, nil, windows.OPEN_ALWAYS, windows.FILE_ATTRIBUTE_NORMAL, 0) // stays open
	return err != windows.ERROR_SHARING_VIOLATION
}
