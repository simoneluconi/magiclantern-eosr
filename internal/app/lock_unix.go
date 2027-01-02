//go:build !windows

package app

import "golang.org/x/sys/unix"

// lock takes the file for this process; false when another one has it.
func lock(file string) bool {
	f, err := unix.Open(file, unix.O_CREAT|unix.O_RDWR|unix.O_CLOEXEC, 0o600) // stays open
	if err != nil {
		return true
	}
	if unix.Flock(f, unix.LOCK_EX|unix.LOCK_NB) == unix.EWOULDBLOCK {
		unix.Close(f)
		return false
	}
	return true
}
