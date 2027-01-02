package camera

import (
	"bytes"
	"encoding/binary"
	"errors"
	"image"
	"image/jpeg"
	"testing"
	"time"
)

// script is a camera that answers with what the test wrote, in transfers of any size.
type script struct {
	t      *testing.T
	wrote  [][]byte
	reads  [][]byte
	closed bool
}

func (s *script) write(b []byte, _ time.Duration) error {
	s.wrote = append(s.wrote, bytes.Clone(b))
	return nil
}

func (s *script) read(b []byte, _ time.Duration) (int, error) {
	if len(s.reads) == 0 {
		return 0, errTimeout
	}
	n := copy(b, s.reads[0])
	if n == len(s.reads[0]) {
		s.reads = s.reads[1:]
	} else {
		s.reads[0] = s.reads[0][n:]
	}
	return n, nil
}

func (s *script) close() { s.closed = true }

func connected(t *testing.T) (*bulkConn, *script) {
	s := &script{t: t}
	return &bulkConn{pipe: s, buf: make([]byte, 64)}, s
}

func TestBulk(t *testing.T) {
	picture := bytes.Repeat([]byte{1, 2, 3, 4, 5}, 50000)
	data := container(kindData, opLiveView, 1, nil, picture)
	c, s := connected(t)
	s.reads = [][]byte{data[:512], data[512:1024], data[1024:200000], data[200000:], {}, container(kindResponse, OK, 1, []uint32{7, 8}, nil)}
	r, err := c.Do(opLiveView, []uint32{0x400000, 0, 0}, nil, true)
	if err != nil || r.Code != OK || !bytes.Equal(r.Data, picture) || len(r.Params) != 2 || r.Params[1] != 8 {
		t.Fatalf("%v %x %d %v", err, r.Code, len(r.Data), r.Params)
	}
	want := container(kindCommand, opLiveView, 1, []uint32{0x400000, 0, 0}, nil)
	if len(s.wrote) != 1 || !bytes.Equal(s.wrote[0], want) {
		t.Fatalf("sent %x", s.wrote)
	}
}

func TestBulkTogether(t *testing.T) { // data and answer in one transfer
	c, s := connected(t)
	s.reads = [][]byte{append(container(kindData, opModule, 1, nil, []byte("proto=1\n")), container(kindResponse, OK, 1, nil, nil)...)}
	r, err := c.Do(opModule, []uint32{1, 1}, nil, true)
	if err != nil || string(r.Data) != "proto=1\n" {
		t.Fatal(err, r)
	}
	if len(c.rest) != 0 {
		t.Fatal("something left")
	}
}

func TestBulkSkipsOldAnswers(t *testing.T) {
	c, s := connected(t)
	c.id = 9
	s.reads = [][]byte{container(kindResponse, OK, 9, nil, nil), container(kindEvent, 0xc101, 0, nil, nil), container(kindResponse, NotReady, 10, nil, nil)}
	if r, err := c.Do(opLiveView, nil, nil, true); err != nil || r.Code != NotReady {
		t.Fatal(err, r)
	}
}

func TestBulkNonsense(t *testing.T) {
	c, s := connected(t)
	s.reads = [][]byte{bytes.Repeat([]byte{0xff}, 64)}
	if _, err := c.Do(opGetEvent, nil, nil, true); err == nil {
		t.Fatal("no error")
	}
	c, _ = connected(t)
	if _, err := c.Do(opGetEvent, nil, nil, true); !errors.Is(err, errTimeout) {
		t.Fatal(err)
	}
}

func TestSendData(t *testing.T) {
	c, s := connected(t)
	s.reads = [][]byte{container(kindResponse, OK, 1, nil, nil)}
	cam := &Camera{c}
	if err := cam.setProp(propEVFOutput, 3); err != nil {
		t.Fatal(err)
	}
	if len(s.wrote) != 2 || binary.LittleEndian.Uint16(s.wrote[1][4:]) != kindData || len(s.wrote[1]) != 24 || s.wrote[1][20] != 3 {
		t.Fatalf("%x", s.wrote)
	}
}

func TestUpload(t *testing.T) {
	c, s := connected(t)
	s.reads = [][]byte{container(kindResponse, OK, 1, nil, nil)}
	cam := &Camera{c}
	if ok, err := cam.Upload("A/B.EN", []byte("x\n")); !ok || err != nil {
		t.Fatal(ok, err)
	}
	if got := s.wrote[1][12:]; string(got) != "\x06\x00\x00\x00A/B.ENx\n" {
		t.Fatalf("%q", got)
	}
	// sizes in whole packets stop the camera: never sent
	if ok, err := cam.Upload("A/B.EN", make([]byte, 512-12-4-6)); ok || err == nil {
		t.Fatal("sent")
	}
}

func TestDecode(t *testing.T) { // the Mac's two parts, in every form they could have
	answer := container(kindResponse, OK, 5, []uint32{3}, nil)
	pure := []byte("payload of some length")
	for _, x := range [][2][]byte{{pure, answer}, {answer, pure}, {container(kindData, opModule, 5, nil, pure), answer}} {
		r, err := decode(opModule, x[0], x[1], nil)
		if err != nil || r.Code != OK || !bytes.Equal(r.Data, pure) || len(r.Params) != 1 {
			t.Fatal(err, r)
		}
	}
	if r, err := decode(opFocus, nil, answer, nil); err != nil || len(r.Data) != 0 {
		t.Fatal(err, r)
	}
	gone := errors.New("gone")
	if _, err := decode(opFocus, nil, nil, gone); err != gone {
		t.Fatal(err)
	}
	if _, err := decode(opFocus, []byte{1, 2}, []byte{3}, nil); err == nil {
		t.Fatal("no error")
	}
}

func TestPicture(t *testing.T) {
	var b bytes.Buffer
	jpeg.Encode(&b, image.NewGray(image.Rect(0, 0, 1920, 1080)), nil)
	j := b.Bytes()
	if w, h := Dimensions(j); w != 1920 || h != 1080 {
		t.Fatal(w, h)
	}
	// a part before the size with a length that has the same bits as the 2 in front of it
	note := append([]byte{0xff, 0xd8, 0xff, 0xfe, 0, 10}, make([]byte, 8)...)
	if w, h := Dimensions(append(note, j[2:]...)); w != 1920 || h != 1080 {
		t.Fatal(w, h)
	}
	block := func(kind uint32, p []byte) []byte {
		b := binary.LittleEndian.AppendUint32(nil, uint32(8+len(p)))
		return append(binary.LittleEndian.AppendUint32(b, kind), p...)
	}
	if got := Picture(append(block(9, []byte{1, 2, 3, 4}), block(1, j)...)); !bytes.Equal(got, j) {
		t.Fatal(len(got))
	}
	for _, bad := range [][]byte{nil, {1, 2, 3}, block(1, nil), {0xff, 0xff, 0xff, 0xff, 1, 0, 0, 0, 1}, block(1, j)[:100]} {
		if Picture(bad) != nil {
			t.Fatal("found a picture")
		}
	}
	for i := range 40 {
		Dimensions(j[:i])
	}
}

func TestStatus(t *testing.T) {
	s, err := ParseStatus([]byte("proto=1\nml=2027-01-02.R6.190\non=1\nsize=2\nquality=1\nactive=3840x2160\nblocked=0\nrefused=\nmovie=1\nlv=1\nrec=0\nfps=5994\n" +
		"setok=1\nntsc=1\nkind=185\nback=55\ntemp=61\nheat=79\nbattery=100\nservo=1\nmf=0\nfaceonly=1\nusb=2\nusbshort=1\n\x00"))
	if err != nil || !s.On || s.Size != 2 || s.Quality != 1 || s.Active != "3840x2160" || !s.Movie || !s.LiveView || s.FPS != 59.94 || !s.CanSet ||
		!s.NTSC || !s.Changed || s.Temp != 61 || !s.Servo || !s.FaceOnly || s.Manual || s.USB != 2 {
		t.Fatalf("%v %+v", err, s)
	}
	if _, err := ParseStatus([]byte("hello")); err == nil {
		t.Fatal("no error")
	}
}
