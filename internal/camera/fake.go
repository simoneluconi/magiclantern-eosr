//go:build fakecam

package camera

import (
	"bytes"
	"encoding/binary"
	"encoding/json"
	"fmt"
	"image"
	"image/color"
	"image/jpeg"
	"os"
	"strings"
	"sync"
	"time"
)

// A camera for the tests: go build -tags fakecam. What it is and does stands in the JSON file that WEBCAM_FAKE names;
// the tests change the file while the program runs, and read what the program did from the same file with ".did".

type fakeState struct {
	Open      string // "", "none", "other", "permission", "busy"
	Name      string // what it says it is; "" the EOS R6
	ML        bool
	Module    bool
	Files     map[string]string // on the card
	Status    map[string]string // the module's answer
	Rate      float64           // pictures a second
	KB        int               // at least
	CantAllow bool
	Off       bool // the person switched the webcam off in Magic Lantern's menu
	Hang      bool // the camera answers no more
}

type fakeConn struct {
	mu      sync.Mutex
	remote  bool
	temp    string
	last    time.Time
	n       int
	onAgain bool   // after Off
	kind    string // the user's movie setting, while ours is in
	goodbye time.Time
	set     map[string]string // what the program set; it goes before the file
}

func init() { Open = fakeOpen }

func fakeRead() (s fakeState) {
	b, _ := os.ReadFile(os.Getenv("WEBCAM_FAKE"))
	json.Unmarshal(b, &s)
	return s
}

func fakeDid(format string, v ...any) {
	f, err := os.OpenFile(os.Getenv("WEBCAM_FAKE")+".did", os.O_APPEND|os.O_CREATE|os.O_WRONLY, 0o600)
	if err == nil {
		fmt.Fprintf(f, format+"\n", v...)
		f.Close()
	}
}

func fakeOpen() (Conn, error) {
	switch fakeRead().Open {
	case "":
		fakeDid("open")
		return &fakeConn{set: map[string]string{}}, nil
	case "permission":
		Found = 0x32f5
		return nil, ErrPermission
	case "strange":
		return nil, fmt.Errorf("the moon is in the way")
	case "stuck":
		return nil, ErrStuck
	case "busy":
		return nil, ErrBusy
	}
	return nil, ErrNone
}

func (c *fakeConn) Close() { fakeDid("close") }

func (c *fakeConn) status(s fakeState) map[string]string {
	m := map[string]string{"proto": "1", "ml": "2027-01-02.R6.190", "model": "Canon EOS R6", "supported": "1", "port": "R6.190", "name": "EOS R6",
		"sizes": "1920x1080:594:365,2560x1440:1050:635,3840x2160:2230:1395", "usb2kb": "35000", "rates": "2500,5000",
		"on": "1", "size": "0", "quality": "0", "blocked": "", "blockedtext": "", "refused": "",
		"lv": "0", "rec": "0", "fps": "2500", "setok": "0", "back": "0", "temp": "44", "heat": "93",
		"battery": "86", "servo": "1", "mf": "0", "faceonly": "0", "usb": "3", "usbshort": "0"}
	for k, v := range s.Status {
		m[k] = v
	}
	for k, v := range c.set {
		m[k] = v
	}
	if !s.Off {
		c.onAgain = false
	} else if !c.onAgain {
		m["on"] = "0"
	}
	if c.remote && s.Status["lv"] == "" {
		m["lv"] = "1"
		if s.Status["setok"] == "" {
			m["setok"] = "1"
		}
	}
	return m
}

func fakeAnswer(m map[string]string) string {
	var b strings.Builder
	for k, v := range m {
		fmt.Fprintf(&b, "%s=%s\n", k, v)
	}
	return b.String()
}

// deviceInfo is the standard answer with only what the program reads.
func deviceInfo(name string) []byte {
	text := func(s string) []byte {
		b := []byte{byte(len(s) + 1)}
		for _, c := range []byte(s + "\x00") {
			b = append(b, c, 0)
		}
		return b
	}
	b := append(make([]byte, 8), 0, 0, 0) // no text, no mode
	for range 5 {
		b = append(b, 1, 0, 0, 0, 7, 7)
	}
	return append(append(b, text("Canon Inc.")...), text(name)...)
}

func (c *fakeConn) Do(op uint16, p []uint32, send []byte, receive bool) (Reply, error) {
	s := fakeRead()
	if s.Hang {
		select {} // as Windows' driver: no time limit
	}
	if s.Open != "" {
		return Reply{}, ErrNone // the cable is out
	}
	ok := Reply{Code: OK}
	switch op {
	case opDeviceInfo:
		if s.Name == "" {
			s.Name = "Canon EOS R6"
		}
		ok.Data = deviceInfo(s.Name)
	case opRemoteMode:
		c.remote = p[0] == 1
		fakeDid("remote %d", p[0])
	case opSetProp:
		fakeDid("prop %x %d", binary.LittleEndian.Uint32(send[4:]), binary.LittleEndian.Uint32(send[8:]))
	case opFocus:
		fakeDid("focus")
	case opFocusEnd:
		fakeDid("focus end")
	case opML:
		if !s.ML {
			return Reply{Code: NotSupported}, nil
		}
		switch p[0] {
		case mlTemp:
			c.temp = string(send)
		case mlDownload:
			f, there := s.Files[c.temp]
			if !there {
				return Reply{Code: 0x2002}, nil
			}
			ok.Data = []byte(f)
		case mlUpload:
			n := binary.LittleEndian.Uint32(send)
			fakeDid("upload %s %q", send[4:4+n], send[4+n:])
		}
	case opModule:
		if !s.Module {
			return Reply{Code: NotSupported}, nil
		}
		if p[0] == 1 {
			if c.set["back"] == "1" && s.Status["rec"] != "1" && !c.goodbye.IsZero() && time.Since(c.goodbye) > 500*time.Millisecond {
				delete(c.set, "back")
				delete(c.set, "fps")
				delete(c.set, "blocked")
				fakeDid("the user's setting is back")
			}
			ok.Data = []byte(fakeAnswer(c.status(s)))
			return ok, nil
		}
		fakeDid("set %d %d", p[1], p[2])
		v := fmt.Sprint(p[2])
		switch p[1] {
		case SetOn:
			c.set["on"] = v
			c.onAgain = s.Off
			if s.Status["refused"] != "" {
				c.set["refused"] = "" // it tries again
			}
		case SetSize:
			c.set["size"] = v
		case SetQuality:
			c.set["quality"] = v
		case SetFast:
			if c.status(s)["setok"] == "1" {
				c.set["fps"], c.set["blocked"], c.set["back"] = map[string]string{"0": "2500", "1": "5000"}[v], "", "1"
			}
		case SetServo:
			c.set["servo"] = v
		case Goodbye:
			c.goodbye = time.Now()
		}
	case opLiveView:
		rate := s.Rate
		if rate == 0 {
			rate = 25
		}
		if !c.remote || time.Since(c.last) < time.Duration(float64(time.Second)/rate) {
			return Reply{Code: NotReady}, nil
		}
		c.last = time.Now()
		c.n++
		m := c.status(s)
		if m["lv"] != "1" {
			return Reply{Code: NotReady}, nil
		}
		w, h := 1024, 576
		if st, err := ParseStatus([]byte(fakeAnswer(m))); err == nil && st.Blocked == "" {
			w, h = st.Sizes[st.Size].W, st.Sizes[st.Size].H
		}
		j := fakePicture(w, h, c.n)
		b := binary.LittleEndian.AppendUint32(nil, uint32(8+len(j)))
		b = append(binary.LittleEndian.AppendUint32(b, 1), j...)
		ok.Data = append(binary.LittleEndian.AppendUint32(binary.LittleEndian.AppendUint32(b, 16), 9), make([]byte, 8)...)
	}
	return ok, nil
}

var fakePictures = map[[2]int][]byte{}

// fakePicture is a sunset; a number in a comment makes each one different.
func fakePicture(w, h, n int) []byte {
	k := [2]int{w, h}
	if fakePictures[k] == nil {
		m := image.NewRGBA(image.Rect(0, 0, w, h))
		for y := range h {
			f := float64(y) / float64(h)
			sky := color.RGBA{uint8(60 + 180*f), uint8(50 + 90*f), uint8(120 - 20*f), 255}
			for x := range w {
				c := sky
				dx, dy := float64(x)/float64(w)-.62, (f-.52)*9/16
				if dx*dx+dy*dy < .0035 {
					c = color.RGBA{255, 226, 160, 255}
				}
				if g := float64(x) / float64(w); f > .72+.1*(g-.5)*(g-.5)*4-.06*g || f > .6+abs(g-.3)*.9 {
					c = color.RGBA{44, 34, 62, 255}
				}
				m.SetRGBA(x, y, c)
			}
		}
		var b bytes.Buffer
		jpeg.Encode(&b, m, &jpeg.Options{Quality: 85})
		fakePictures[k] = b.Bytes()
	}
	j := fakePictures[k]
	note := fmt.Sprintf("%08d", n)
	return append(append([]byte{0xff, 0xd8, 0xff, 0xfe, 0, byte(2 + len(note))}, note...), j[2:]...)
}

func abs(f float64) float64 { return max(f, -f) }
