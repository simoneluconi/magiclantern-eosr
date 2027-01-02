package mlfiles

import "regexp"

var (
	reCamera   = regexp.MustCompile(`Camera   : ([0-9A-Za-z]+)`)
	reFirmware = regexp.MustCompile(`Firmware : ([0-9A-Za-z]+)`)
)

// OtherCamera tells if this autoexec.bin is Magic Lantern for something else than the R6 with firmware 1.9.0.
func OtherCamera(b []byte) bool {
	c, f := reCamera.FindSubmatch(b), reFirmware.FindSubmatch(b)
	return c != nil && string(c[1]) != "R6" || f != nil && string(f[1]) != "190"
}
