// Package disk finds the memory cards of this computer and, for the helper, opens one of them for writing its
// first sectors. Everything that depends on the system is in disk_<system>.go.
package disk

import (
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"fmt"
	"io"
)

// Card is one volume on a removable disk.
type Card struct {
	Device    string // "E:", "/dev/sdb1", "/dev/disk4s1"
	Disk      string // the whole disk it is on
	Label     string
	FS        string // "FAT32", "exFAT", or what the system calls it
	Serial    string // serial number of the file system; on a Mac the UUID made from it
	Size      int64  // of the volume
	DiskSize  int64
	Offset    int64 // where the volume starts on the disk; 0 = no partition table
	Mount     string
	Removable bool
	System    bool // the computer runs from this disk
	Locked    bool // write protected, usually the small switch on the card
	BootLabel string
}

const (
	minSize    = 120 << 20
	maxSize    = 2200 << 30      // the largest SDXC cards, with some room
	ScriptSize = int64(32) << 30 // Canon Basic scripts run only from SDHC cards
)

// Reasons why a card can't be used. They are also keys of the texts shown to the user.
const (
	NotRemovable = "not-removable"
	SystemDisk   = "system-disk"
	NoPartition  = "no-partition"
	BadSize      = "bad-size"
	NotWhole     = "not-whole-card"
	BadFS        = "bad-fs"
	LockedCard   = "locked"
	TooBig       = "too-big-for-unlock"
	UnlockFS     = "fs-for-unlock"
)

// Refuse says why this volume must not be written, or "" if it may. The page uses it to choose what to show, and
// the helper asks it again by itself before it writes.
func (c Card) Refuse() string {
	switch {
	case c.System:
		return SystemDisk
	case !c.Removable:
		return NotRemovable
	case c.DiskSize < minSize || c.DiskSize > maxSize || c.Size < minSize || c.Size > c.DiskSize:
		return BadSize
	case c.FS != "FAT32" && c.FS != "exFAT":
		return BadFS
	case c.Offset <= 0:
		return NoPartition
	case c.Size < c.DiskSize/10*9:
		// the camera makes one partition as large as the card; anything else isn't a card for a camera
		return NotWhole
	case c.Serial == "":
		return BadFS
	case c.Locked:
		return LockedCard
	}
	return ""
}

// RefuseUnlock is Refuse plus what the camera's script needs.
func (c Card) RefuseUnlock() string {
	if r := c.Refuse(); r != "" {
		return r
	}
	if c.DiskSize > ScriptSize {
		return TooBig
	}
	if c.FS != "FAT32" {
		return UnlockFS
	}
	return ""
}

// ID names this card, with this formatting, in this reader. It changes if any of them does.
func (c Card) ID() string {
	h := sha256.Sum256([]byte(fmt.Sprintf("%s|%s|%s|%d|%d|%d", c.Device, c.FS, c.Serial, c.Size, c.DiskSize, c.Offset)))
	return hex.EncodeToString(h[:8])
}

// SameAs: the same file system on a card of the same size, maybe in another reader or under another name.
func (c Card) SameAs(o Card) bool {
	return c.FS == o.FS && c.Serial == o.Serial && c.Size == o.Size && c.Offset == o.Offset
}

var (
	ErrNotFound = errors.New("card not found")
	ErrBusy     = errors.New("card in use by another program")
	ErrDenied   = errors.New("no permission to write the first sectors")
	ErrDeclined = errors.New("permission request refused")
)

// Raw is an open volume, all to ourselves: nothing else is using it until Close.
type Raw interface {
	io.ReaderAt
	io.WriterAt
	// Flush sends everything to the card and forgets what the system remembers of it, so that the next ReadAt
	// really reads the card.
	Flush() error
	Close() error
}

// Find lists the cards again and returns the one with this device name.
func Find(device string) (Card, error) {
	cards, err := List()
	if err != nil {
		return Card{}, err
	}
	for _, c := range cards {
		if c.Device == device {
			return c, nil
		}
	}
	return Card{}, ErrNotFound
}

// ByID lists the cards again and returns the one with this ID.
func ByID(id string) (Card, error) {
	cards, err := List()
	if err != nil {
		return Card{}, err
	}
	for _, c := range cards {
		if c.ID() == id {
			return c, nil
		}
	}
	return Card{}, ErrNotFound
}

// Again finds the same card after it was unmounted, whatever its device is called now.
func Again(old Card) (Card, error) {
	cards, err := List()
	if err != nil {
		return Card{}, err
	}
	for _, c := range cards {
		if c.SameAs(old) {
			return c, nil
		}
	}
	return Card{}, ErrNotFound
}
