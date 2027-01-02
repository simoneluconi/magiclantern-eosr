package disk

import (
	"encoding/binary"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"syscall"
	"time"
	"unsafe"

	"golang.org/x/sys/windows"
)

// set by the test build only (testdevices_windows.go)
var testDisk = func(bus uint32, letter string) bool { return false }

const (
	fsctlLock           = 0x90018
	fsctlUnlock         = 0x9001C
	fsctlDismount       = 0x90020
	ioctlVolumeExtents  = 0x560000
	ioctlDiskGeometryEx = 0x700A0
	ioctlStorageQuery   = 0x2D1400
	ioctlMediaRemoval   = 0x2D4804
	ioctlEjectMedia     = 0x2D4808
	readOnlyVolume      = 0x80000
	shareAll            = windows.FILE_SHARE_READ | windows.FILE_SHARE_WRITE
	unbuffered          = 0x20000000 // FILE_FLAG_NO_BUFFERING
	writeThrough        = 0x80000000 // FILE_FLAG_WRITE_THROUGH
	errUnrecognizedVol  = syscall.Errno(1005)
	alignment           = 4096
)

var (
	kernel32         = windows.NewLazySystemDLL("kernel32.dll")
	setErrorMode     = kernel32.NewProc("SetErrorMode")
	getDiskFreeSpace = kernel32.NewProc("GetDiskFreeSpaceW")
)

func init() {
	// SEM_FAILCRITICALERRORS: no "insert a disk" windows for empty readers
	setErrorMode.Call(1)
}

func open(path string, access, flags uint32) (windows.Handle, error) {
	p, err := windows.UTF16PtrFromString(path)
	if err != nil {
		return 0, err
	}
	return windows.CreateFile(p, access, shareAll, nil, windows.OPEN_EXISTING, flags, 0)
}

func ioctl(h windows.Handle, code uint32, in, out []byte) (int, error) {
	var n uint32
	var pi, po *byte
	if len(in) > 0 {
		pi = &in[0]
	}
	if len(out) > 0 {
		po = &out[0]
	}
	err := windows.DeviceIoControl(h, code, pi, uint32(len(in)), po, uint32(len(out)), &n, nil)
	return int(n), err
}

type extent struct {
	disk           uint32
	offset, length int64
}

// volumeExtents needs no rights: the volume is opened without read or write access.
func volumeExtents(letter string) ([]extent, error) {
	h, err := open(`\\.\`+letter, 0, 0)
	if err != nil {
		return nil, err
	}
	defer windows.CloseHandle(h)
	buf := make([]byte, 8+24*32)
	if _, err := ioctl(h, ioctlVolumeExtents, nil, buf); err != nil {
		return nil, err
	}
	var list []extent
	for i := range min(int(binary.LittleEndian.Uint32(buf)), 32) {
		e := buf[8+24*i:]
		list = append(list, extent{binary.LittleEndian.Uint32(e), int64(binary.LittleEndian.Uint64(e[8:])), int64(binary.LittleEndian.Uint64(e[16:]))})
	}
	return list, nil
}

// diskInfo gives the size and the bus of a whole disk, again without any right.
func diskInfo(n uint32) (size int64, bus uint32, err error) {
	h, err := open(fmt.Sprintf(`\\.\PhysicalDrive%d`, n), 0, 0)
	if err != nil {
		return 0, 0, err
	}
	defer windows.CloseHandle(h)
	geo := make([]byte, 256)
	if _, err := ioctl(h, ioctlDiskGeometryEx, nil, geo); err != nil {
		return 0, 0, err
	}
	size = int64(binary.LittleEndian.Uint64(geo[24:]))
	desc := make([]byte, 1024)
	if n, err := ioctl(h, ioctlStorageQuery, make([]byte, 12), desc); err == nil && n >= 32 {
		bus = binary.LittleEndian.Uint32(desc[28:])
	}
	return size, bus, nil
}

// systemDisks are the disks Windows itself is on.
func systemDisks() (map[uint32]bool, error) {
	dir, err := windows.GetSystemWindowsDirectory()
	if err != nil || len(dir) < 2 {
		return nil, errors.New("can't tell which disk Windows is on")
	}
	ext, err := volumeExtents(dir[:2])
	if err != nil {
		return nil, err
	}
	m := map[uint32]bool{}
	for _, e := range ext {
		m[e.disk] = true
	}
	return m, nil
}

// List returns the volumes of every removable disk, usable or not.
func List() ([]Card, error) {
	mask, err := windows.GetLogicalDrives()
	if err != nil {
		return nil, err
	}
	system, err := systemDisks()
	if err != nil {
		return nil, err
	}
	var cards []Card
	for i := range 26 {
		if mask&(1<<i) == 0 {
			continue
		}
		letter := string(rune('A'+i)) + ":"
		root := letter + `\`
		rootp, _ := windows.UTF16PtrFromString(root)
		kind := windows.GetDriveType(rootp)
		if kind != windows.DRIVE_REMOVABLE && kind != windows.DRIVE_FIXED {
			continue
		}
		ext, err := volumeExtents(letter)
		if err != nil || len(ext) != 1 {
			continue // empty reader, or not a plain disk
		}
		c := Card{Device: letter, Disk: fmt.Sprintf("disk %d", ext[0].disk), Size: ext[0].length, Offset: ext[0].offset,
			System: system[ext[0].disk]}
		size, bus, err := diskInfo(ext[0].disk)
		if err != nil || size == 0 {
			continue
		}
		c.DiskSize = size
		c.Removable = kind == windows.DRIVE_REMOVABLE || testDisk(bus, letter)
		if !c.Removable {
			continue
		}
		var label, fs [64]uint16
		var serial, maxLen, flags uint32
		err = windows.GetVolumeInformation(rootp, &label[0], 64, &serial, &maxLen, &flags, &fs[0], 64)
		switch {
		case err == nil:
			c.Label, c.FS = windows.UTF16ToString(label[:]), windows.UTF16ToString(fs[:])
			c.Serial = fmt.Sprintf("%04X-%04X", serial>>16, serial&0xffff)
			c.Mount, c.Locked = root, flags&readOnlyVolume != 0
		case errors.Is(err, errUnrecognizedVol):
			c.FS = "unknown"
		default:
			continue
		}
		cards = append(cards, c)
	}
	return cards, nil
}

func aligned(size int) []byte {
	b := make([]byte, size+alignment)
	skip := alignment - int(uintptr(unsafe.Pointer(&b[0]))%alignment)
	return b[skip : skip+size]
}

func readAt(h windows.Handle, p []byte, off int64) (int, error) {
	buf := aligned(len(p))
	o := windows.Overlapped{Offset: uint32(off), OffsetHigh: uint32(off >> 32)}
	var n uint32
	if err := windows.ReadFile(h, buf, &n, &o); err != nil {
		return 0, err
	}
	copy(p, buf[:n])
	if int(n) != len(p) {
		return int(n), errors.New("short read")
	}
	return int(n), nil
}

// ReadBoot tries to read the first sectors without any special right.
func ReadBoot(c Card, size int) ([]byte, error) {
	h, err := open(`\\.\`+c.Device, windows.GENERIC_READ, 0)
	if err != nil {
		return nil, err
	}
	defer windows.CloseHandle(h)
	b := make([]byte, size)
	_, err = readAt(h, b, 0)
	return b, err
}

type rawVolume struct{ h windows.Handle }

func (r rawVolume) ReadAt(p []byte, off int64) (int, error) { return readAt(r.h, p, off) }

func (r rawVolume) WriteAt(p []byte, off int64) (int, error) {
	buf := aligned(len(p))
	copy(buf, p)
	o := windows.Overlapped{Offset: uint32(off), OffsetHigh: uint32(off >> 32)}
	var n uint32
	if err := windows.WriteFile(r.h, buf, &n, &o); err != nil {
		return 0, err
	}
	if int(n) != len(p) {
		return int(n), errors.New("short write")
	}
	return int(n), nil
}

// The volume is open unbuffered and write-through: writes are on the card when they return, and reads always come from
// the card. There is no file system left to flush on a dismounted volume, and Windows says so with "not ready" (seen on
// Windows Server 2025): not an error, the caller reads everything back anyway.
func (r rawVolume) Flush() error {
	if err := windows.FlushFileBuffers(r.h); err != nil && !errors.Is(err, windows.ERROR_NOT_READY) {
		return err
	}
	return nil
}

func (r rawVolume) Close() error {
	ioctl(r.h, fsctlUnlock, nil, nil)
	return windows.CloseHandle(r.h)
}

// OpenRaw locks and dismounts the volume, so that the file system can't write its own copy of the first sectors
// over ours, and keeps it so until Close. Windows mounts it again by itself at the next access.
func OpenRaw(c Card) (Raw, error) {
	h, err := open(`\\.\`+c.Device, windows.GENERIC_READ|windows.GENERIC_WRITE, unbuffered|writeThrough)
	if errors.Is(err, os.ErrPermission) {
		return nil, ErrDenied
	}
	if err != nil {
		return nil, err
	}
	// files copied just before must be on the card before the volume goes away
	windows.FlushFileBuffers(h)
	for try := 0; ; try++ {
		if _, err = ioctl(h, fsctlLock, nil, nil); err == nil {
			break
		}
		if try == 20 {
			windows.CloseHandle(h)
			return nil, ErrBusy
		}
		time.Sleep(500 * time.Millisecond)
	}
	if _, err = ioctl(h, fsctlDismount, nil, nil); err != nil {
		rawVolume{h}.Close()
		return nil, err
	}
	return rawVolume{h}, nil
}

// Mount waits until Windows shows the files of the card again and returns the card as it is now.
func Mount(c Card) (Card, error) {
	for range 20 {
		if now, err := Again(c); err == nil && now.Mount != "" {
			if _, err := os.ReadDir(now.Mount); err == nil {
				return now, nil
			}
		}
		time.Sleep(500 * time.Millisecond)
	}
	return Card{}, ErrNotFound
}

// Eject makes the card safe to pull. Works as a normal user on removable disks; if Windows refuses, the same as
// "Eject" in File Explorer is tried.
func Eject(c Card) error {
	if raw, err := OpenRaw(c); err == nil {
		r := raw.(rawVolume)
		ioctl(r.h, ioctlMediaRemoval, []byte{0}, nil)
		_, err = ioctl(r.h, ioctlEjectMedia, nil, nil)
		r.Close()
		if err == nil {
			return nil
		}
	}
	// Device is always one letter and a colon: nothing to escape
	cmd := exec.Command("powershell.exe", "-NoProfile", "-NonInteractive", "-Command",
		"(New-Object -ComObject Shell.Application).Namespace(17).ParseName('"+c.Device+"').InvokeVerb('Eject'); Start-Sleep 3")
	cmd.SysProcAttr = &syscall.SysProcAttr{HideWindow: true, CreationFlags: windows.CREATE_NO_WINDOW}
	cmd.Run()
	if _, err := Again(c); errors.Is(err, ErrNotFound) {
		return nil
	}
	return ErrBusy
}

// SyncVolume sends everything written on this volume to the card. Every file was already flushed on its own; this
// adds the folders, where Windows allows it.
func SyncVolume(root string) error {
	if p, err := windows.UTF16PtrFromString(root); err != nil || windows.GetDriveType(p) != windows.DRIVE_REMOVABLE {
		return nil // never open another disk for writing, not even for this
	}
	h, err := open(`\\.\`+root[:2], windows.GENERIC_READ|windows.GENERIC_WRITE, 0)
	if err != nil {
		return nil
	}
	defer windows.CloseHandle(h)
	windows.FlushFileBuffers(h)
	return nil
}

// Free is the free space, and the size of one cluster.
func Free(root string) (free, cluster int64, err error) {
	p, err := windows.UTF16PtrFromString(root)
	if err != nil {
		return 0, 0, err
	}
	var avail uint64
	if err := windows.GetDiskFreeSpaceEx(p, &avail, nil, nil); err != nil {
		return 0, 0, err
	}
	var perCluster, perSector, a, b uint32
	getDiskFreeSpace.Call(uintptr(unsafe.Pointer(p)), uintptr(unsafe.Pointer(&perCluster)), uintptr(unsafe.Pointer(&perSector)),
		uintptr(unsafe.Pointer(&a)), uintptr(unsafe.Pointer(&b)))
	return int64(avail), max(int64(perCluster)*int64(perSector), 512), nil
}

// ReadFile reads a file from the card itself, not from the system's memory.
func ReadFile(path string) ([]byte, error) {
	h, err := open(path, windows.GENERIC_READ, unbuffered)
	if err != nil {
		return nil, &os.PathError{Op: "open", Path: path, Err: err}
	}
	defer windows.CloseHandle(h)
	var out []byte
	buf := aligned(1 << 18)
	for {
		var n uint32
		err := windows.ReadFile(h, buf, &n, nil)
		if err != nil && !errors.Is(err, windows.ERROR_HANDLE_EOF) {
			return nil, &os.PathError{Op: "read", Path: path, Err: err}
		}
		if n == 0 {
			return out, nil
		}
		out = append(out, buf[:n]...)
		if int(n) < len(buf) {
			return out, nil
		}
	}
}
