// Package camera talks to the camera over USB. Conn is the way to it, one for each system; Camera on top of it knows
// the commands: Canon's live view, and the state and settings of Magic Lantern's usbcam module.
package camera

import (
	"bytes"
	"encoding/binary"
	"errors"
	"fmt"
	"slices"
	"strconv"
	"strings"
	"time"
	"unicode/utf16"
)

// Vendor is Canon on USB. Any of its cameras will do: what it can is asked, not known from the number.
const Vendor = 0x04a9

// Prefer are USB product numbers that are taken first when several cameras are connected.
var Prefer []int

// Found is the product number of the last camera found.
var Found int

// pick chooses one of the connected cameras by their product numbers; -1 for none.
func pick(products []int) int {
	best := -1
	for i, p := range products {
		if slices.Contains(Prefer, p) {
			best = i
			break
		} else if best < 0 {
			best = i
		}
	}
	if best >= 0 {
		Found = products[best]
	}
	return best
}

var (
	ErrNone       = errors.New("no camera")
	ErrPermission = errors.New("no permission to use the camera")
	ErrBusy       = errors.New("another program is using the camera")
	ErrStuck      = errors.New("the system's driver gave up on the camera")
)

// Reply is what the camera answers to one operation.
type Reply struct {
	Code   uint16
	Params []uint32
	Data   []byte // valid until the next operation
}

// Conn carries one PTP operation at a time. send and receive are never both used. An error means that the connection
// is lost: a refusal by the camera is a Code.
type Conn interface {
	Do(op uint16, params []uint32, send []byte, receive bool) (Reply, error)
	Close()
}

// Open finds the camera and connects to it. Tests put their own here.
var Open = open

// PTP codes
const (
	opDeviceInfo  = 0x1001
	opOpenSession = 0x1002
	opSetProp     = 0x9110
	opRemoteMode  = 0x9114
	opEventMode   = 0x9115
	opGetEvent    = 0x9116
	opKeepOn      = 0x911d
	opLiveView    = 0x9153
	opFocus       = 0x9154
	opFocusEnd    = 0x9160
	opModule      = 0x9998 // the usbcam module
	opML          = 0x9999 // Magic Lantern

	OK           = 0x2001
	NotSupported = 0x2005
	AlreadyOpen  = 0x201e
	NotReady     = 0xa102

	propEVFMode   = 0xd1b3
	propEVFOutput = 0xd1b0

	mlVersion  = 0
	mlUpload   = 5
	mlDownload = 6
	mlTemp     = 4
)

// Camera is one connected camera. Not for use by several goroutines at once.
type Camera struct{ conn Conn }

func Connect() (*Camera, error) {
	c, err := Open()
	if err != nil {
		return nil, err
	}
	return &Camera{c}, nil
}

func (c *Camera) Close() { c.conn.Close() }

// HasML says whether Magic Lantern runs on the camera.
func (c *Camera) HasML() (bool, error) {
	r, err := c.conn.Do(opML, []uint32{mlVersion}, nil, false)
	return err == nil && r.Code == OK, err
}

// Model is the name that the camera gives itself: "Canon EOS R6". "" when it doesn't say it.
func (c *Camera) Model() (string, error) {
	r, err := c.conn.Do(opDeviceInfo, nil, nil, true)
	if err != nil || r.Code != OK {
		return "", err
	}
	return model(r.Data), nil
}

// model reads the standard answer: numbers, a text, a number, five lists of numbers, then manufacturer and model.
func model(b []byte) string {
	take := func(n int) []byte {
		if n < 0 || n > len(b) {
			b = nil
			return make([]byte, 4)
		}
		x := b[:n]
		b = b[n:]
		return x
	}
	text := func() string { // the number of characters, then two bytes each, with a zero at the end
		n := int(take(1)[0])
		u := make([]uint16, 0, n)
		for range n {
			if c := binary.LittleEndian.Uint16(take(2)); c != 0 {
				u = append(u, c)
			}
		}
		return string(utf16.Decode(u))
	}
	take(8)
	text()
	take(2)
	for range 5 {
		if n := binary.LittleEndian.Uint32(take(4)); n < 1<<16 {
			take(2 * int(n))
		} else {
			return ""
		}
	}
	text()
	return text()
}

// ---- the module

// Set commands of the module.
const (
	SetOn = iota + 1
	SetSize
	SetQuality
	SetFast
	SetServo
	Goodbye
)

// Words of the module for what is in the way, when the program has something to do with it; the others are for the
// page only. Size and Crop: Canon's movie setting is not the right one, which SetFast changes.
const (
	BlockedMovie   = "movie"   // not in movie mode
	BlockedRestart = "restart" // the dial is on movie, and the camera didn't follow it
	BlockedSize    = "size"
	BlockedCrop    = "crop"
)

// Size is a picture that the camera can send, with its KB in high quality and with less data.
type Size struct {
	W  int    `json:"w"`
	H  int    `json:"h"`
	KB [2]int `json:"kb"`
}

// Status is the module's answer.
type Status struct {
	ML        string // version of Magic Lantern
	Model     string // the camera's own name for itself
	Supported bool   // the module knows this camera; if not, nothing below is filled

	// what this camera can do
	Port     string // Magic Lantern's name for the camera and its firmware: "R6.190"
	Name     string
	Sizes    []Size
	USB2     int       // KB a second that USB 2 passes
	Rates    []float64 // one or two frame rates to choose from
	CanServo bool      // it has continuous focus

	// how things are
	On       bool
	Size     int // of Sizes
	Quality  int // 0 high, 1 less data
	Active   string
	Blocked  string // a word, "" nothing is in the way
	Text     string // the same for people
	Refused  string // why the module switched itself off
	Restart  bool   // ... and a new start of the camera helps
	LiveView bool
	Rec      bool
	FPS      float64
	CanSet   bool // the program may choose Canon's movie setting, and the user's comes back exactly
	Temp     int
	Heat     int // budget left, %
	Battery  int
	Servo    bool // Canon's Movie Servo AF: continuous focus
	Manual   bool // the lens is on MF
	FaceOnly bool // Magic Lantern's Face-only AF
	USB      int  // 2, 3, or 0 not known
	Changed  bool // a Canon setting is ours, the user's has still to come back
}

func ParseStatus(b []byte) (Status, error) {
	m := map[string]string{}
	for l := range strings.Lines(string(b)) {
		if k, v, ok := strings.Cut(strings.TrimRight(l, "\r\n\x00"), "="); ok {
			m[k] = v
		}
	}
	n := func(k string) int { v, _ := strconv.Atoi(m[k]); return v }
	if n("proto") < 1 {
		return Status{}, errors.New("not an answer of the module")
	}
	s := Status{
		ML: m["ml"], Model: m["model"], Supported: n("supported") == 1, Port: m["port"], Name: m["name"], USB2: n("usb2kb"),
		CanServo: n("servo") >= 0, On: n("on") == 1, Size: n("size"), Quality: n("quality"), Active: m["active"],
		Blocked: m["blocked"], Text: m["blockedtext"], Refused: m["refused"], Restart: n("restart") == 1, LiveView: n("lv") == 1, Rec: n("rec") != 0,
		FPS: float64(n("fps")) / 100, CanSet: n("setok") == 1, Temp: n("temp"), Heat: n("heat"), Battery: n("battery"),
		Servo: n("servo") == 1, Manual: n("mf") == 1, FaceOnly: n("faceonly") == 1, USB: n("usb"), Changed: n("back") != 0,
	}
	if !s.Supported {
		return s, nil
	}
	for v := range strings.SplitSeq(m["sizes"], ",") {
		var z Size
		if k, _ := fmt.Sscanf(v, "%dx%d:%d:%d", &z.W, &z.H, &z.KB[0], &z.KB[1]); k != 4 || z.W < 16 || z.H < 16 || z.KB[0] < 1 || z.KB[1] < 1 {
			return Status{}, errors.New("sizes: " + v)
		}
		s.Sizes = append(s.Sizes, z)
	}
	for v := range strings.SplitSeq(m["rates"], ",") {
		k, _ := strconv.Atoi(v)
		if k < 100 {
			return Status{}, errors.New("rates: " + v)
		}
		s.Rates = append(s.Rates, float64(k)/100)
	}
	if s.Size < 0 || s.Size >= len(s.Sizes) {
		return Status{}, errors.New("size")
	}
	return s, nil
}

// Status asks the module. ok is false when it isn't there. The module takes the question as a sign that the program
// is alive: when it hears no more, it puts the user's settings back by itself.
func (c *Camera) Status() (s Status, ok bool, err error) {
	r, err := c.conn.Do(opModule, []uint32{1, 1}, nil, true)
	if err != nil || r.Code != OK {
		return Status{}, false, err
	}
	s, bad := ParseStatus(r.Data)
	return s, bad == nil, nil
}

// What Restore found.
const (
	Restored  = ""      // the user's own settings are back
	Recording = "rec"   // they come back when the clip has ended
	Unknown   = "later" // not seen; the module does it by itself as soon as it can
)

// Restore says goodbye and waits until the user's own settings are back: it needs the live view for that.
func (c *Camera) Restore() string {
	if ok, err := c.Set(Goodbye, 0); err != nil || !ok {
		return Unknown
	}
	for end := time.Now().Add(6 * time.Second); time.Now().Before(end); time.Sleep(200 * time.Millisecond) {
		r, err := c.conn.Do(opModule, []uint32{1, 0}, nil, true) // 0: no sign of life
		if err != nil || r.Code != OK {
			return Unknown
		}
		s, err := ParseStatus(r.Data)
		switch {
		case err != nil:
			return Unknown
		case !s.Changed:
			time.Sleep(700 * time.Millisecond) // the live view starts again with it
			return Restored
		case s.Rec:
			return Recording
		}
	}
	return Unknown
}

// Set changes one of the module's settings.
func (c *Camera) Set(what, value int) (bool, error) {
	r, err := c.conn.Do(opModule, []uint32{2, uint32(what), uint32(value)}, nil, false)
	return err == nil && r.Code == OK, err
}

// ---- files on the card, through Magic Lantern

// Download reads a file of the card with Magic Lantern; nil if it isn't there.
func (c *Camera) Download(path string) ([]byte, error) {
	if r, err := c.conn.Do(opML, []uint32{mlTemp, 0}, []byte(path), false); err != nil || r.Code != OK {
		return nil, err
	}
	r, err := c.conn.Do(opML, []uint32{mlDownload}, nil, true)
	if err != nil || r.Code != OK {
		return nil, err
	}
	return bytes.Clone(r.Data), nil
}

// Upload writes a small file on the card. Only before Remote: a camera can stop (the R6 does) after an upload in a
// session that had its live view.
func (c *Camera) Upload(path string, content []byte) (bool, error) {
	b := binary.LittleEndian.AppendUint32(nil, uint32(len(path)))
	b = append(append(b, path...), content...)
	if (len(b)+12)%512 == 0 {
		return false, fmt.Errorf("a size that the camera doesn't take")
	}
	r, err := c.conn.Do(opML, []uint32{mlUpload}, b, false)
	return err == nil && r.Code == OK, err
}

// ---- Canon's live view

func (c *Camera) setProp(prop, value uint32) error {
	b := binary.LittleEndian.AppendUint32(nil, 12)
	b = binary.LittleEndian.AppendUint32(b, prop)
	b = binary.LittleEndian.AppendUint32(b, value)
	_, err := c.conn.Do(opSetProp, nil, b, false)
	return err
}

// Remote starts the live view for the computer; the camera's own screen keeps it too.
func (c *Camera) Remote() error {
	for _, op := range []uint16{opRemoteMode, opEventMode} {
		if _, err := c.conn.Do(op, []uint32{1}, nil, false); err != nil {
			return err
		}
	}
	if err := c.Events(); err != nil {
		return err
	}
	if err := c.setProp(propEVFMode, 1); err != nil {
		return err
	}
	return c.setProp(propEVFOutput, 3)
}

// Local gives the camera back: the live view goes on, on the camera's own screen only. Without the remote mode, and
// without a session, Canon would show a black screen as long as the cable is in.
func (c *Camera) Local() { c.setProp(propEVFOutput, 1) }

// Events empties Canon's queue of events; it must not grow.
func (c *Camera) Events() error {
	_, err := c.conn.Do(opGetEvent, nil, nil, true)
	return err
}

// KeepOn tells the camera not to switch itself off.
func (c *Camera) KeepOn() error {
	_, err := c.conn.Do(opKeepOn, nil, nil, false)
	return err
}

// Focus focuses once.
func (c *Camera) Focus() error {
	_, err := c.conn.Do(opFocus, nil, nil, false)
	return err
}

func (c *Camera) FocusEnd() error {
	_, err := c.conn.Do(opFocusEnd, nil, nil, false)
	return err
}

// Frame returns the next picture, a JPEG of its own, or nil when there is none yet.
func (c *Camera) Frame() ([]byte, error) {
	r, err := c.conn.Do(opLiveView, []uint32{0x400000, 0, 0}, nil, true)
	if err != nil || r.Code != OK {
		return nil, err
	}
	return bytes.Clone(Picture(r.Data)), nil
}

// Picture finds the JPEG in an answer: blocks of size, type and content.
func Picture(d []byte) []byte {
	for len(d) >= 8 {
		n := binary.LittleEndian.Uint32(d)
		if n < 8 || uint64(n) > uint64(len(d)) {
			return nil
		}
		if b := d[8:n]; len(b) > 4 && b[0] == 0xff && b[1] == 0xd8 {
			return b
		}
		d = d[n:]
	}
	return nil
}

// Dimensions reads the size of a JPEG.
func Dimensions(j []byte) (w, h int) {
	for i := 2; i+9 < len(j) && j[i] == 0xff; {
		if m := j[i+1]; m >= 0xc0 && m <= 0xc2 {
			return int(j[i+7])<<8 | int(j[i+8]), int(j[i+5])<<8 | int(j[i+6])
		}
		i += 2 + (int(j[i+2])<<8 | int(j[i+3]))
	}
	return 0, 0
}

const answerTime = 20 * time.Second // more than the camera needs for anything we ask
