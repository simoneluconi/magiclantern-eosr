package disk

import (
	"bytes"
	"errors"
	"os"
	"os/exec"
	"strings"
	"syscall"
	"time"

	"golang.org/x/sys/unix"
)

// set by the test build only (testdevices_darwin.go)
var testDisk = func(info map[string]any) bool { return false }

func diskutil(args ...string) (map[string]any, error) {
	out, err := exec.Command("/usr/sbin/diskutil", args...).Output()
	if err != nil {
		return nil, err
	}
	v, err := parsePlist(out)
	if err != nil {
		return nil, err
	}
	m, ok := v.(map[string]any)
	if !ok {
		return nil, errors.New("unexpected answer from diskutil")
	}
	return m, nil
}

// List returns the volumes of every removable disk, usable or not.
func List() ([]Card, error) {
	all, err := diskutil("list", "-plist")
	if err != nil {
		return nil, err
	}
	var cards []Card
	disks, _ := all["AllDisksAndPartitions"].([]any)
	for _, d := range disks {
		dm, _ := d.(map[string]any)
		name, _ := dm["DeviceIdentifier"].(string)
		whole, err := diskutil("info", "-plist", name)
		if err != nil {
			continue
		}
		parts, _ := dm["Partitions"].([]any)
		if len(parts) == 0 {
			parts = []any{dm}
		}
		var found []Card
		system := false
		for _, p := range parts {
			pm, _ := p.(map[string]any)
			pname, _ := pm["DeviceIdentifier"].(string)
			part, err := diskutil("info", "-plist", pname)
			if err != nil {
				continue
			}
			c := cardFrom(whole, part)
			c.Removable = c.Removable || testDisk(whole)
			system = system || c.Mount == "/" || strings.HasPrefix(c.Mount, "/System")
			found = append(found, c)
		}
		for _, c := range found {
			c.System = system
			if c.Removable {
				cards = append(cards, c)
			}
		}
	}
	return cards, nil
}

func rawName(c Card) string { return strings.Replace(c.Device, "/dev/disk", "/dev/rdisk", 1) }

// ReadBoot tries to read the first sectors without any special right. macOS normally refuses.
func ReadBoot(c Card, size int) ([]byte, error) {
	f, err := os.Open(rawName(c))
	if err != nil {
		return nil, err
	}
	defer f.Close()
	b := make([]byte, size)
	_, err = f.ReadAt(b, 0)
	return b, err
}

type rawFile struct{ *os.File }

// /dev/rdisk isn't cached by the system; this is for the cache of the card reader
func (r rawFile) Flush() error {
	unix.IoctlSetInt(int(r.Fd()), 0x20006416, 0) // DKIOCSYNCHRONIZECACHE
	return nil
}

// OpenRaw unmounts the card and opens it for writing: directly if we may, otherwise through authopen, the
// system's own tool that asks for the password and hands over the open device. A program started as root with
// osascript is often refused on removable disks ("Operation not permitted"), authopen is not.
func OpenRaw(c Card) (Raw, error) {
	if err := unmount(c); err != nil {
		return nil, err
	}
	f, err := os.OpenFile(rawName(c), os.O_RDWR, 0)
	if err == nil {
		return rawFile{f}, nil
	}
	if os.Geteuid() != 0 && errors.Is(err, os.ErrPermission) {
		f, err = authopen(rawName(c))
	}
	if err == nil {
		return rawFile{f}, nil
	}
	mountNow(c) // leave the card as it was
	switch {
	case errors.Is(err, syscall.EBUSY):
		return nil, ErrBusy
	case errors.Is(err, os.ErrPermission):
		return nil, ErrDenied
	}
	return nil, err
}

func authopen(path string) (*os.File, error) {
	fds, err := unix.Socketpair(unix.AF_UNIX, unix.SOCK_STREAM, 0)
	if err != nil {
		return nil, err
	}
	ours, theirs := fds[0], os.NewFile(uintptr(fds[1]), "authopen")
	unix.CloseOnExec(ours)
	defer unix.Close(ours)
	cmd := exec.Command("/usr/libexec/authopen", "-stdoutpipe", "-o", "2", path) // 2 = O_RDWR
	var stderr bytes.Buffer
	cmd.Stdout, cmd.Stderr = theirs, &stderr
	start := time.Now()
	err = cmd.Start()
	theirs.Close()
	if err != nil {
		return nil, err
	}
	buf, oob := make([]byte, 64), make([]byte, unix.CmsgSpace(4))
	_, oobn, _, _, rerr := unix.Recvmsg(ours, buf, oob, 0)
	werr := cmd.Wait()
	if rerr == nil && oobn > 0 {
		if msgs, err := unix.ParseSocketControlMessage(oob[:oobn]); err == nil && len(msgs) > 0 {
			if got, err := unix.ParseUnixRights(&msgs[0]); err == nil && len(got) > 0 {
				unix.CloseOnExec(got[0])
				return os.NewFile(uintptr(got[0]), path), nil
			}
		}
	}
	text := strings.ToLower(stderr.String())
	if strings.Contains(text, "not permitted") || strings.Contains(text, "permission") || time.Since(start) < time.Second {
		return nil, ErrDenied // the system said no, not the person
	}
	if werr == nil {
		return nil, ErrDenied
	}
	return nil, ErrDeclined
}

func unmount(c Card) error {
	for try := 0; ; try++ {
		now, err := Find(c.Device)
		if err != nil {
			return err
		}
		if now.Mount == "" {
			return nil
		}
		if exec.Command("/usr/sbin/diskutil", "unmount", c.Device).Run() == nil {
			return nil
		}
		if try == 9 {
			return ErrBusy
		}
		time.Sleep(500 * time.Millisecond)
	}
}

func mountNow(c Card) { exec.Command("/usr/sbin/diskutil", "mount", c.Device).Run() }

// Mount makes the files of the card visible again and returns the card as it is now.
func Mount(c Card) (Card, error) {
	for range 10 {
		now, err := Again(c)
		if err == nil && now.Mount != "" {
			return now, nil
		}
		if err == nil {
			mountNow(now)
		}
		time.Sleep(500 * time.Millisecond)
	}
	return Card{}, ErrNotFound
}

// Eject writes everything out and ejects the card.
func Eject(c Card) error {
	if exec.Command("/usr/sbin/diskutil", "eject", c.Disk).Run() != nil {
		return ErrBusy
	}
	return nil
}

// SyncVolume sends everything written to the cards.
func SyncVolume(root string) error { return unix.Sync() }

// Free is the free space, and the size of one cluster.
func Free(root string) (free, cluster int64, err error) {
	var s unix.Statfs_t
	if err := unix.Statfs(root, &s); err != nil {
		return 0, 0, err
	}
	return int64(s.Bavail) * int64(s.Bsize), int64(s.Bsize), nil
}

// ReadFile reads a file from the card itself, not from the system's memory.
func ReadFile(path string) ([]byte, error) {
	f, err := os.Open(path)
	if err != nil {
		return nil, err
	}
	defer f.Close()
	unix.FcntlInt(f.Fd(), unix.F_NOCACHE, 1)
	st, err := f.Stat()
	if err != nil {
		return nil, err
	}
	b := make([]byte, st.Size())
	if len(b) == 0 {
		return b, nil
	}
	_, err = f.ReadAt(b, 0)
	return b, err
}
