package camera

import (
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"time"
	"unsafe"

	"golang.org/x/sys/unix"
)

// Linux: the kernel gives programs the USB pipes of a device (usbfs).

const sysUSB = "/sys/bus/usb/devices"

const (
	usbClaim      = 0x8004550f
	usbRelease    = 0x80045510
	usbBulk       = 0xc0185502
	usbIoctl      = 0xc0105512
	usbClearHalt  = 0x80045515
	usbDisconnect = 0x5516
)

type bulkTransfer struct {
	endpoint, length, timeout uint32
	_                         uint32
	data                      unsafe.Pointer
}

type driverIoctl struct {
	iface, code int32
	data        unsafe.Pointer
}

type usbfs struct {
	f       *os.File
	in, out uint32
	iface   uint32
	chunk   int
}

func hexFile(dir, name string) int {
	b, _ := os.ReadFile(filepath.Join(dir, name))
	n, err := strconv.ParseInt(strings.TrimSpace(string(b)), 16, 32)
	if err != nil {
		return -1
	}
	return int(n)
}

// find returns the device file of the camera and its still image interface.
func find() (path, dir string, err error) {
	list, _ := filepath.Glob(sysUSB + "/*/idVendor")
	var paths, dirs []string
	var products []int
	for _, v := range list {
		d := filepath.Dir(v)
		if hexFile(d, "idVendor") != Vendor {
			continue
		}
		if hexFile(d+"/"+filepath.Base(d)+":1.0", "bInterfaceClass") != 6 { // a printer, a scanner; or not ready yet
			continue
		}
		bus, _ := os.ReadFile(d + "/busnum")
		dev, _ := os.ReadFile(d + "/devnum")
		b, e1 := strconv.Atoi(strings.TrimSpace(string(bus)))
		n, e2 := strconv.Atoi(strings.TrimSpace(string(dev)))
		if e1 == nil && e2 == nil {
			paths, dirs, products = append(paths, fmt.Sprintf("/dev/bus/usb/%03d/%03d", b, n)), append(dirs, d), append(products, hexFile(d, "idProduct"))
		}
	}
	if i := pick(products); i >= 0 {
		return paths[i], dirs[i], nil
	}
	return "", "", ErrNone
}

func open() (Conn, error) {
	path, dir, err := find()
	if err != nil {
		return nil, err
	}
	p := &usbfs{chunk: 1 << 20}
	// interface 0 is the still image one: two bulk endpoints
	eps, _ := filepath.Glob(dir + "/*:1.0/ep_*")
	for _, e := range eps {
		t, _ := os.ReadFile(e + "/type")
		a := hexFile(e, "bEndpointAddress")
		if strings.TrimSpace(string(t)) != "Bulk" || a < 0 {
			continue
		}
		if a&0x80 != 0 {
			p.in = uint32(a)
		} else {
			p.out = uint32(a)
		}
	}
	if p.in == 0 || p.out == 0 {
		return nil, ErrNone // just plugged in, not ready yet
	}
	p.f, err = os.OpenFile(path, os.O_RDWR, 0)
	switch {
	case errors.Is(err, os.ErrPermission):
		return nil, ErrPermission
	case errors.Is(err, os.ErrNotExist):
		return nil, ErrNone
	case err != nil:
		return nil, err
	}
	err = p.ioctl(usbClaim, unsafe.Pointer(&p.iface))
	if errors.Is(err, unix.EBUSY) {
		letGo(path)
		for i := 0; i < 20 && errors.Is(err, unix.EBUSY); i++ {
			time.Sleep(100 * time.Millisecond)
			err = p.ioctl(usbClaim, unsafe.Pointer(&p.iface))
		}
	}
	driver := func() string {
		l, _ := filepath.Glob(dir + "/*:1.0/driver")
		for _, d := range l {
			if t, err := os.Readlink(d); err == nil {
				return filepath.Base(t)
			}
		}
		return ""
	}
	if errors.Is(err, unix.EBUSY) && driver() != "usbfs" { // a driver of the kernel; usbfs is another program, which keeps it
		x := driverIoctl{code: usbDisconnect}
		p.ioctl(usbIoctl, unsafe.Pointer(&x))
		err = p.ioctl(usbClaim, unsafe.Pointer(&p.iface))
	}
	if err != nil {
		p.f.Close()
		if errors.Is(err, unix.EBUSY) {
			return nil, ErrBusy
		}
		return nil, err
	}
	c, err := newBulk(p)
	if err != nil {
		return nil, err
	}
	return c, nil
}

// letGo asks the desktop to let this camera go: the file manager opens every camera that is plugged in. Others stay.
func letGo(path string) {
	if g, err := exec.LookPath("gio"); err == nil {
		list, _ := exec.Command(g, "mount", "-li").Output()
		if root := mounted(string(list), path); root != "" {
			exec.Command(g, "mount", "-u", root).Run()
		}
	}
}

// mounted finds the address of a camera in what "gio mount -li" says: each volume has the device file and the address.
// Without the device file: the only camera there is, if it's only one.
func mounted(list, path string) string {
	root, only, n := "", "", 0
	for _, volume := range regexp.MustCompile(`(?m)^ *Volume\(`).Split(list, -1) {
		if m := regexp.MustCompile(`gphoto2://[^\s']+`).FindString(volume); m != "" {
			if m != only {
				only = m
				n++
			}
			if strings.Contains(volume, "'"+path+"'") {
				root = m
			}
		}
	}
	if root == "" && n == 1 {
		root = only
	}
	return root
}

func (p *usbfs) ioctl(code uintptr, arg unsafe.Pointer) error {
	for {
		_, _, e := unix.Syscall(unix.SYS_IOCTL, p.f.Fd(), code, uintptr(arg))
		if e == unix.EINTR {
			continue
		}
		if e != 0 {
			return e
		}
		return nil
	}
}

func (p *usbfs) transfer(endpoint uint32, b []byte, limit time.Duration) (int, error) {
	if len(b) > p.chunk {
		b = b[:p.chunk]
	}
	t := bulkTransfer{endpoint: endpoint, length: uint32(len(b)), timeout: uint32(limit.Milliseconds())}
	if len(b) > 0 {
		t.data = unsafe.Pointer(&b[0])
	}
	for {
		n, _, e := unix.Syscall(unix.SYS_IOCTL, p.f.Fd(), usbBulk, uintptr(unsafe.Pointer(&t)))
		switch e {
		case 0:
			return int(n), nil
		case unix.EINTR:
		case unix.ENOMEM: // the kernel wants the buffer in one piece
			if p.chunk <= 1<<14 {
				return 0, e
			}
			p.chunk /= 2
			if len(b) > p.chunk {
				b = b[:p.chunk]
				t.length = uint32(len(b))
			}
		case unix.ETIMEDOUT:
			return 0, errTimeout
		case unix.EPIPE: // the camera stopped the pipe: once more after clearing it
			p.ioctl(usbClearHalt, unsafe.Pointer(&endpoint))
			return 0, e
		default:
			return 0, e
		}
	}
}

func (p *usbfs) write(b []byte, limit time.Duration) error {
	whole := len(b)
	for len(b) > 0 {
		n, err := p.transfer(p.out, b, limit)
		if err != nil {
			return err
		}
		b = b[n:]
	}
	if whole%1024 == 0 || whole%512 == 0 { // the end of a transfer of whole packets is an empty one
		p.transfer(p.out, nil, limit)
	}
	return nil
}

func (p *usbfs) read(b []byte, limit time.Duration) (int, error) { return p.transfer(p.in, b, limit) }

func (p *usbfs) close() {
	p.ioctl(usbRelease, unsafe.Pointer(&p.iface))
	p.f.Close()
}

// CanAllow says whether this system can be asked for the permission in a window.
func CanAllow() bool { _, err := exec.LookPath("pkexec"); return err == nil }

func rule() string {
	return fmt.Sprintf(`# Magic Lantern Webcam: the person at this computer may use this Canon camera
SUBSYSTEM=="usb", ATTR{idVendor}=="%04x", ATTR{idProduct}=="%04x", MODE="0660", TAG+="uaccess"
`, Vendor, Found)
}

// Allow gives the person at this computer the use of the camera, for good. The system asks for the password.
func Allow() error {
	file := fmt.Sprintf("/etc/udev/rules.d/70-magic-lantern-webcam-%04x.rules", Found) // one for each model
	cmd := exec.Command("pkexec", "sh", "-c", `printf '%s' "$1" > "$2" && udevadm control --reload && udevadm trigger --subsystem-match=usb --attr-match=idVendor=04a9`, "sh", rule(), file)
	return cmd.Run()
}
