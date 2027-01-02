package camera

import (
	"os"
	"testing"
)

func TestMain(m *testing.M) { // the Mac's camera service needs the main thread
	code := 0
	Main(func() { code = m.Run() })
	os.Exit(code)
}
