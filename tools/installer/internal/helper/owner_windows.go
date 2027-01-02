package helper

import "os"

// Windows: os.Root doesn't leave the folder, O_EXCL doesn't replace anything, and the two file names are ours.
func checkOwner(dir *os.Root, owner int) error { return nil }

func giveTo(f *os.File, owner int) {}
