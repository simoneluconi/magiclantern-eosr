package disk

import (
	"path/filepath"
	"strings"
)

// InUse: another program has the file open for itself. Only Windows does that.
func InUse(err error) bool { return false }

// sight is all that says which card is at a place, and since when.
type sight struct{ mount, disk, size, serial string }

func look(c Card) (sight, error) {
	name := filepath.Base(c.Device)
	dev := readLine("/sys/class/block/" + name + "/dev")
	s := sight{
		disk:   readLine("/sys/block/" + filepath.Base(c.Disk) + "/diskseq"), // another number after every change of card
		size:   readLine("/sys/class/block/" + name + "/size"),
		serial: strings.ToUpper(udev(dev)["ID_FS_UUID"]),
	}
	for _, m := range mounts() {
		if m.point == c.Mount {
			s.mount = m.id + " " + m.dev // the last one is on top
		}
	}
	if dev == "" || s.size == "" || s.size == "0" || !strings.HasSuffix(s.mount, " "+dev) {
		return s, ErrNotFound
	}
	return s, nil
}

// hold must not keep anything of the card open. Linux keeps a file system alive as long as somebody has a folder of
// it open, and in a USB reader the next card gets the same device: what is written then lands on that card, in the
// places where the first one had room.
func hold(c Card) (*Held, error) {
	was, err := look(c)
	if err == nil && was.serial != c.Serial {
		err = ErrChanged
	}
	if err != nil {
		return nil, err
	}
	return &Held{card: c, look: func() error {
		now, err := look(c)
		if err == nil && now != was {
			err = ErrChanged
		}
		return err
	}}, nil
}
