package disk

import (
	"errors"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"syscall"
	"time"
	"unicode/utf8"

	"golang.org/x/sys/unix"
)

// set by the test build only (testdevices_linux.go)
var (
	testDisk = func(name string) bool { return false }
	mountCmd = func(dev string) *exec.Cmd {
		return exec.Command("udisksctl", "mount", "--no-user-interaction", "-b", dev)
	}
	unmountCmd = func(dev string) *exec.Cmd {
		return exec.Command("udisksctl", "unmount", "--no-user-interaction", "-b", dev)
	}
)

func readLine(path string) string {
	b, _ := os.ReadFile(path)
	return strings.TrimSpace(string(b))
}

func readInt(path string) int64 {
	n, _ := strconv.ParseInt(readLine(path), 10, 64)
	return n
}

type mount struct{ id, dev, point, fs, opts string }

func mounts() []mount {
	b, _ := os.ReadFile("/proc/self/mountinfo")
	return parseMounts(string(b))
}

func parseMounts(text string) []mount {
	var list []mount
	unescape := strings.NewReplacer(`\040`, " ", `\011`, "\t", `\012`, "\n", `\134`, `\`)
	for _, line := range strings.Split(text, "\n") {
		left, right, ok := strings.Cut(line, " - ")
		f, r := strings.Fields(left), strings.Fields(right)
		if !ok || len(f) < 6 || len(r) < 3 {
			continue
		}
		list = append(list, mount{id: f[0], dev: f[2], point: unescape.Replace(f[4]), fs: r[0], opts: f[5] + "," + r[2]})
	}
	return list
}

// places the computer itself runs from: a disk mounted there is never a card for the camera
func systemPlace(p string) bool {
	for _, s := range []string{"/boot", "/home", "/usr", "/var", "/efi", "/opt", "/srv", "/root"} {
		if p == s || strings.HasPrefix(p, s+"/") {
			return true
		}
	}
	return p == "/"
}

func udev(dev string) map[string]string {
	m := map[string]string{}
	b, _ := os.ReadFile("/run/udev/data/b" + dev)
	for _, line := range strings.Split(string(b), "\n") {
		if rest, ok := strings.CutPrefix(line, "E:"); ok {
			k, v, _ := strings.Cut(rest, "=")
			m[k] = v
		}
	}
	return m
}

func fsName(u map[string]string) string {
	switch t := u["ID_FS_TYPE"]; t {
	case "vfat":
		return u["ID_FS_VERSION"] // FAT12, FAT16, FAT32
	case "exfat":
		return "exFAT"
	default:
		return t
	}
}

var reHex = regexp.MustCompile(`\\x[0-9a-f]{2}`)

// labelOf: ID_FS_LABEL has "_" for everything that isn't plain ASCII, the encoded one has it all
func labelOf(u map[string]string) string {
	s := reHex.ReplaceAllStringFunc(u["ID_FS_LABEL_ENC"], func(x string) string {
		n, _ := strconv.ParseUint(x[2:], 16, 8)
		return string([]byte{byte(n)})
	})
	if s = strings.TrimSpace(s); s == "" || !utf8.ValidString(s) {
		return u["ID_FS_LABEL"]
	}
	return s
}

// List returns the volumes of every removable disk, usable or not.
func List() ([]Card, error) {
	disks, err := os.ReadDir("/sys/block")
	if err != nil {
		return nil, err
	}
	all := mounts()
	var swaps string
	if b, err := os.ReadFile("/proc/swaps"); err == nil {
		swaps = string(b)
	}
	var cards []Card
	for _, d := range disks {
		name := d.Name()
		sys := "/sys/block/" + name
		// SD slots on the computer's own bus say "not removable", and have the type instead
		removable := readInt(sys+"/removable") == 1 || readLine(sys+"/device/type") == "SD" || testDisk(name)
		if !removable || readInt(sys+"/size") == 0 || strings.HasPrefix(name, "sr") {
			continue
		}
		base := Card{Disk: "/dev/" + name, DiskSize: readInt(sys+"/size") * 512, Removable: true, Locked: readInt(sys+"/ro") == 1}
		type part struct {
			name, sys string
			offset    int64
		}
		var parts []part
		entries, _ := os.ReadDir(sys)
		for _, e := range entries {
			if p := sys + "/" + e.Name(); strings.HasPrefix(e.Name(), name) && readLine(p+"/partition") != "" {
				parts = append(parts, part{e.Name(), p, readInt(p+"/start") * 512})
			}
		}
		if len(parts) == 0 {
			parts = append(parts, part{name, sys, 0})
		}
		var found []Card
		system := strings.Contains(swaps, "/dev/"+name)
		for _, p := range parts {
			c := base
			c.Device, c.Offset, c.Size = "/dev/"+p.name, p.offset, readInt(p.sys+"/size")*512
			dev := readLine(p.sys + "/dev")
			u := udev(dev)
			c.FS, c.Label, c.Serial, c.BootLabel = fsName(u), labelOf(u), strings.ToUpper(u["ID_FS_UUID"]), u["ID_FS_LABEL_FATBOOT"]
			holders, _ := os.ReadDir(p.sys + "/holders")
			system = system || len(holders) > 0
			for _, m := range all {
				if m.dev != dev {
					continue
				}
				system = system || systemPlace(m.point)
				if c.Mount == "" {
					c.Mount = m.point
					if strings.HasPrefix(m.opts, "ro,") || strings.Contains(m.opts, ",ro,") {
						c.Locked = true
					}
				}
			}
			found = append(found, c)
		}
		for _, c := range found {
			c.System = system
			cards = append(cards, c)
		}
	}
	return cards, nil
}

// ReadBoot tries to read the first sectors without any special right. Most systems refuse.
func ReadBoot(c Card, size int) ([]byte, error) {
	f, err := os.Open(c.Device)
	if err != nil {
		return nil, err
	}
	defer f.Close()
	b := make([]byte, size)
	_, err = f.ReadAt(b, 0)
	return b, err
}

type rawFile struct{ *os.File }

func (r rawFile) Flush() error {
	if err := r.Sync(); err != nil {
		return err
	}
	// only root may do it; without it the check reads the system's copy, which was written out just now
	unix.IoctlSetInt(int(r.Fd()), unix.BLKFLSBUF, 0)
	return nil
}

// OpenRaw unmounts the card and opens it for writing.
func OpenRaw(c Card) (Raw, error) {
	// is writing allowed at all? Ask before touching anything
	if err := unix.Access(c.Device, unix.W_OK); err != nil {
		return nil, ErrDenied
	}
	if err := unmountAll(c); err != nil {
		return nil, err
	}
	// O_EXCL on a block device: fails while anything has it mounted
	f, err := os.OpenFile(c.Device, os.O_RDWR|unix.O_EXCL, 0)
	switch {
	case errors.Is(err, syscall.EBUSY):
		return nil, ErrBusy
	case errors.Is(err, syscall.EACCES), errors.Is(err, syscall.EPERM):
		return nil, ErrDenied
	case err != nil:
		return nil, err
	}
	return rawFile{f}, nil
}

func mountPoints(c Card) []string {
	var list []string
	dev := readLine("/sys/class/block/" + filepath.Base(c.Device) + "/dev")
	for _, m := range mounts() {
		if m.dev == dev && dev != "" {
			list = append(list, m.point)
		}
	}
	return list
}

func unmountAll(c Card) error {
	for try := 0; ; try++ {
		points := mountPoints(c)
		if len(points) == 0 {
			return nil
		}
		for _, p := range points {
			if os.Geteuid() == 0 {
				unix.Unmount(p, 0)
			} else {
				unmountCmd(c.Device).Run()
			}
		}
		if len(mountPoints(c)) == 0 {
			return nil
		}
		if try == 9 {
			return ErrBusy
		}
		time.Sleep(500 * time.Millisecond)
	}
}

// Mount makes the files of the card visible again and returns the card as it is now.
func Mount(c Card) (Card, error) {
	for try := 0; try < 10; try++ {
		now, err := Again(c)
		if err == nil && now.Mount != "" {
			return now, nil
		}
		if err == nil {
			mountCmd(now.Device).Run()
			if now, err = Again(c); err == nil && now.Mount != "" {
				return now, nil
			}
		}
		time.Sleep(500 * time.Millisecond)
	}
	return Card{}, ErrNotFound
}

// Eject writes everything out and unmounts. The card can then be pulled. (Powering the reader off as file managers
// do would make a built-in reader disappear until the next start.)
func Eject(c Card) error {
	SyncVolume(c.Mount)
	return unmountAll(c)
}

// SyncVolume sends everything written on this volume to the card.
func SyncVolume(root string) error {
	f, err := os.Open(root)
	if err != nil {
		return err
	}
	defer f.Close()
	return unix.Syncfs(int(f.Fd()))
}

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
	if f, err := os.Open(path); err == nil {
		unix.Fadvise(int(f.Fd()), 0, 0, unix.FADV_DONTNEED)
		f.Close()
	}
	return os.ReadFile(path)
}
