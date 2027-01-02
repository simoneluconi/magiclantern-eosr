package disk

import (
	"errors"
	"fmt"

	"golang.org/x/sys/windows"
)

// InUse: another program, often the antivirus, has the file open for itself. It goes away after a moment.
func InUse(err error) bool {
	return errors.Is(err, windows.ERROR_SHARING_VIOLATION) || errors.Is(err, windows.ERROR_LOCK_VIOLATION) ||
		errors.Is(err, windows.ERROR_ACCESS_DENIED) // what a rename says when its target is open
}

// hold: nothing is kept open, because an open folder would stop the program itself from locking the card. The serial
// number and the size of what has the letter now are asked every time.
func hold(c Card) (*Held, error) {
	root, err := windows.UTF16PtrFromString(c.Mount)
	if err != nil {
		return nil, err
	}
	return &Held{card: c, look: func() error {
		var serial uint32
		if err := windows.GetVolumeInformation(root, nil, 0, &serial, nil, nil, nil, 0); err != nil {
			return ErrNotFound
		}
		ext, err := volumeExtents(c.Device)
		if err != nil || len(ext) != 1 {
			return ErrNotFound
		}
		if fmt.Sprintf("%04X-%04X", serial>>16, serial&0xffff) != c.Serial || ext[0].length != c.Size || ext[0].offset != c.Offset {
			return ErrChanged
		}
		return nil
	}}, nil
}
