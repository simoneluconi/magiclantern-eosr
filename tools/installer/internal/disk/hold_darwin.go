package disk

import (
	"errors"
	"io"
	"os"
)

// InUse: another program has the file open for itself. Only Windows does that.
func InUse(err error) bool { return false }

// hold keeps the top folder of the card open. macOS ends a file system by force when its card is pulled: the folder
// is dead then, also if another card comes to the same place. (Not so on Linux, see there.)
func hold(c Card) (*Held, error) {
	dir, err := os.Open(c.Mount)
	if err != nil {
		return nil, err
	}
	return &Held{card: c, done: func() { dir.Close() }, look: func() error {
		ours, err := dir.Stat()
		if err != nil {
			return ErrNotFound // pulled: macOS closes it by force
		}
		now, err := os.Stat(c.Mount)
		if errors.Is(err, os.ErrNotExist) {
			return ErrNotFound
		}
		if err != nil {
			return err
		}
		if !os.SameFile(ours, now) {
			return ErrChanged // or the empty folder where the card was: the caller looks which one it is
		}
		// a pulled card whose folder is still there: nothing can be read from it
		f, err := os.Open(c.Mount)
		if err != nil {
			return ErrNotFound
		}
		defer f.Close()
		if _, err = f.Readdirnames(1); err != nil && err != io.EOF {
			return ErrNotFound
		}
		return nil
	}}, nil
}
