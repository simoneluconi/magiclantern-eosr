package camera

import (
	"encoding/binary"
	"errors"
	"fmt"
	"time"
)

// bulkConn speaks PTP itself over two USB pipes, where the system gives us those (Linux).
type bulkConn struct {
	pipe pipe
	id   uint32
	buf  []byte // what is read; grows to the largest picture
	rest []byte // read already, after the end of a container
}

// pipe is the camera's pair of bulk endpoints.
type pipe interface {
	write(b []byte, limit time.Duration) error
	read(b []byte, limit time.Duration) (int, error) // at most one transfer; ends at a short packet
	close()
}

var errTimeout = errors.New("the camera doesn't answer")

const (
	kindCommand = 1 + iota
	kindData
	kindResponse
	kindEvent
)

const maxAnswer = 64 << 20

func newBulk(p pipe) (*bulkConn, error) {
	c := &bulkConn{pipe: p, buf: make([]byte, 1<<20)}
	// what an earlier program left unread
	for {
		if n, err := p.read(c.buf, 100*time.Millisecond); err != nil || n == 0 {
			if err != nil && !errors.Is(err, errTimeout) {
				p.close()
				return nil, err
			}
			break
		}
	}
	r, err := c.Do(opOpenSession, []uint32{1}, nil, false)
	if err == nil && r.Code != OK && r.Code != AlreadyOpen {
		err = fmt.Errorf("the camera refused the session (%04x)", r.Code)
	}
	if err != nil {
		p.close()
		return nil, err
	}
	return c, nil
}

// Close leaves the session open, see Camera.Local; the next program finds it so.
func (c *bulkConn) Close() { c.pipe.close() }

func container(kind, code uint16, id uint32, params []uint32, payload []byte) []byte {
	le := binary.LittleEndian
	b := make([]byte, 0, 12+4*len(params)+len(payload))
	b = le.AppendUint32(b, uint32(12+4*len(params)+len(payload)))
	b = le.AppendUint16(b, kind)
	b = le.AppendUint16(b, code)
	b = le.AppendUint32(b, id)
	for _, p := range params {
		b = le.AppendUint32(b, p)
	}
	return append(b, payload...)
}

func (c *bulkConn) Do(op uint16, params []uint32, send []byte, receive bool) (Reply, error) {
	c.id++
	if op == opOpenSession {
		c.id = 0
	}
	if err := c.pipe.write(container(kindCommand, op, c.id, params, nil), answerTime); err != nil {
		return Reply{}, err
	}
	if send != nil {
		if err := c.pipe.write(container(kindData, op, c.id, nil, send), answerTime); err != nil {
			return Reply{}, err
		}
	}
	var r Reply
	for {
		kind, code, id, body, err := c.next()
		if err != nil {
			return Reply{}, err
		}
		switch {
		case id != c.id || kind == kindEvent: // the end of an operation that was given up
		case kind == kindData:
			r.Data = append([]byte(nil), body...)
		case kind == kindResponse:
			r.Code = code
			for ; len(body) >= 4; body = body[4:] {
				r.Params = append(r.Params, binary.LittleEndian.Uint32(body))
			}
			return r, nil
		}
	}
}

// next reads one whole container.
func (c *bulkConn) next() (kind, code uint16, id uint32, body []byte, err error) {
	le := binary.LittleEndian
	have := copy(c.buf, c.rest)
	c.rest = nil
	fill := func(want int) error {
		if want > len(c.buf) {
			b := make([]byte, want+1<<16)
			copy(b, c.buf[:have])
			c.buf = b
		}
		for have < want {
			n, err := c.pipe.read(c.buf[have:], answerTime)
			if err != nil {
				return err
			}
			have += n // 0: an empty packet, the end of a data phase
		}
		return nil
	}
	if err = fill(12); err != nil {
		return
	}
	size := int(le.Uint32(c.buf))
	kind, code, id = le.Uint16(c.buf[4:]), le.Uint16(c.buf[6:]), le.Uint32(c.buf[8:])
	if size < 12 || size > maxAnswer || kind < kindData || kind > kindEvent {
		err = errors.New("the camera's answer makes no sense")
		return
	}
	if err = fill(size); err != nil {
		return
	}
	c.rest = append([]byte(nil), c.buf[size:have]...)
	return kind, code, id, c.buf[12:size], nil
}

// decode reads the two parts of the answer that the Mac gives. Apple's documents don't say whether the data has its own header, so it's
// recognised; the same for which of the two is which.
func decode(op uint16, data, answer []byte, failed error) (Reply, error) {
	le := binary.LittleEndian
	head := func(b []byte, kind uint16) bool {
		return len(b) >= 12 && le.Uint16(b[4:]) == kind && int(le.Uint32(b)) == len(b)
	}
	if !head(answer, kindResponse) && head(data, kindResponse) {
		data, answer = answer, data
	}
	if !head(answer, kindResponse) {
		if failed != nil {
			return Reply{}, failed
		}
		return Reply{}, fmt.Errorf("the answer to %04x makes no sense", op)
	}
	if head(data, kindData) && le.Uint16(data[6:]) == op {
		data = data[12:]
	}
	r := Reply{Code: le.Uint16(answer[6:]), Data: data}
	for b := answer[12:]; len(b) >= 4; b = b[4:] {
		r.Params = append(r.Params, le.Uint32(b))
	}
	return r, nil
}
