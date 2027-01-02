package main

import (
	"bytes"
	"encoding/binary"
	"image"
	"image/color"
	"image/png"
)

// drawIcon is the icon of the project's page: two squares, one over the other.
func drawIcon(size int) *image.NRGBA {
	m := image.NewNRGBA(image.Rect(0, 0, size, size))
	const n = 4 // finer grid for smooth edges
	for y := range size {
		for x := range size {
			var r, g, b, a float64
			for i := range n * n {
				u, v := (float64(x)+(float64(i%n)+.5)/n)*16/float64(size), (float64(y)+(float64(i/n)+.5)/n)*16/float64(size)
				in1, in2 := u >= 1 && u < 9 && v >= 1 && v < 9, u >= 7 && u < 15 && v >= 7 && v < 15
				switch {
				case in1 && in2:
					r, g, b, a = r+0xf4, g+0xd8, b+0xce, a+1
				case in1:
					r, g, b, a = r+0xff, g+0x5a, b+0x46, a+1
				case in2:
					r, g, b, a = r+0xf2, g+0xef, b+0xe9, a+1
				}
			}
			if a > 0 {
				m.SetNRGBA(x, y, color.NRGBA{uint8(r / a), uint8(g / a), uint8(b / a), uint8(a * 255 / (n * n))})
			}
		}
	}
	return m
}

func pngIcon(size int) []byte {
	var b bytes.Buffer
	check(png.Encode(&b, drawIcon(size)))
	return b.Bytes()
}

// bmpIcon is the older form that Windows expects for small sizes.
func bmpIcon(size int) []byte {
	var b bytes.Buffer
	le := func(v any) { binary.Write(&b, binary.LittleEndian, v) }
	le([]uint32{40, uint32(size), uint32(size * 2)})
	le([]uint16{1, 32})
	le([]uint32{0, 0, 0, 0, 0, 0})
	m := drawIcon(size)
	for y := size - 1; y >= 0; y-- {
		for x := range size {
			c := m.NRGBAAt(x, y)
			b.Write([]byte{c.B, c.G, c.R, c.A})
		}
	}
	b.Write(make([]byte, (size+31)/32*4*size)) // mask, unused with 32 bits
	return b.Bytes()
}

// icns is the Mac's icon file.
func icns() []byte {
	var body bytes.Buffer
	for _, i := range []struct {
		kind string
		size int
	}{{"ic07", 128}, {"ic08", 256}, {"ic09", 512}, {"ic10", 1024}} {
		p := pngIcon(i.size)
		body.WriteString(i.kind)
		binary.Write(&body, binary.BigEndian, uint32(len(p)+8))
		body.Write(p)
	}
	out := append([]byte("icns"), binary.BigEndian.AppendUint32(nil, uint32(body.Len()+8))...)
	return append(out, body.Bytes()...)
}
