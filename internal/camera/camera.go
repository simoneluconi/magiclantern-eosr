// Package camera talks to the camera over USB. Conn is the way to it, one for each system; Camera on top of it knows
// the commands: Canon's live view, and the state and settings of Magic Lantern's usbcam module.
package camera

import (
	"bytes"
	"encoding/binary"
	"errors"
	"fmt"
	"strconv"
	"strings"
	"time"
)

// The EOS R6 on USB.
const (
	Vendor  = 0x04a9
	Product = 0x32f5
)

var (
	ErrNone       = errors.New("no camera")
	ErrOther      = errors.New("another Canon camera")
	ErrPermission = errors.New("no permission to use the camera")
	ErrBusy       = errors.New("another program is using the camera")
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
	opOpenSession  = 0x1002
	opCloseSession = 0x1003
	opSetProp      = 0x9110
	opRemoteMode   = 0x9114
	opEventMode    = 0x9115
	opGetEvent     = 0x9116
	opKeepOn       = 0x911d
	opLiveView     = 0x9153
	opFocus        = 0x9154
	opFocusEnd     = 0x9160
	opModule       = 0x9998 // the usbcam module
	opML           = 0x9999 // Magic Lantern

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

// Reasons of the module why the larger picture is not there.
const (
	WhyOK = iota
	WhyNotMovie
	WhyRaw
	WhyOpenGate
	WhyDCI
	WhyNot4K
	WhyCrop
	WhyDigitalIS
)

// Status is the module's answer.
type Status struct {
	ML       string // version of Magic Lantern
	On       bool
	Size     int // 0 1080p, 1 1440p, 2 4K
	Quality  int // 0 high, 1 less data
	Active   string
	Blocked  int
	Refused  string
	Movie    bool
	LiveView bool
	Rec      bool
	FPS      float64
	CanSet   bool // the program may choose Canon's 4K setting, and the user's comes back exactly
	NTSC     bool
	Temp     int
	Heat     int // budget left, %
	Battery  int
	Servo    bool // Canon's Movie Servo AF: continuous focus
	Manual   bool // the lens is on MF
	FaceOnly bool // Magic Lantern's Face-only AF
	USB      int  // 2, 3, or 0 not known
	Changed  bool // Canon's movie setting is ours, the user's has still to come back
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
	return Status{
		ML: m["ml"], On: n("on") == 1, Size: n("size"), Quality: n("quality"), Active: m["active"], Blocked: n("blocked"),
		Refused: m["refused"], Movie: n("movie") == 1, LiveView: n("lv") == 1, Rec: n("rec") != 0, FPS: float64(n("fps")) / 100,
		CanSet: n("setok") == 1, NTSC: n("ntsc") == 1, Temp: n("temp"), Heat: n("heat"), Battery: n("battery"),
		Servo: n("servo") == 1, Manual: n("mf") == 1, FaceOnly: n("faceonly") == 1, USB: n("usb"),
		Changed: n("back") != 0,
	}, nil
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

// Restore says goodbye and waits until the user's own movie setting is back: it needs the live view for that.
func (c *Camera) Restore() {
	if ok, err := c.Set(Goodbye, 0); err != nil || !ok {
		return
	}
	for end := time.Now().Add(6 * time.Second); time.Now().Before(end); time.Sleep(200 * time.Millisecond) {
		r, err := c.conn.Do(opModule, []uint32{1, 0}, nil, true) // 0: no sign of life
		if err != nil || r.Code != OK {
			return
		}
		if s, err := ParseStatus(r.Data); err != nil || !s.Changed {
			time.Sleep(700 * time.Millisecond) // the live view starts again with it
			return
		}
	}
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

// Upload writes a small file on the card. Only before Remote: the R6 stops after an upload in a session that had its
// live view.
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

// Local gives the camera back.
func (c *Camera) Local() {
	c.setProp(propEVFMode, 0)
	c.conn.Do(opRemoteMode, []uint32{0}, nil, false)
}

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
