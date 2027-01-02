//go:build testdevices

package disk

import (
	"os"
	"strings"
)

// testName is the one disk that the test build takes for a card: from MLI_TEST_DISK, or from a file next to the
// program, because a helper started with other rights doesn't get our environment.
func testName() string {
	if s := os.Getenv("MLI_TEST_DISK"); s != "" {
		return s
	}
	self, err := os.Executable()
	if err != nil {
		return ""
	}
	b, _ := os.ReadFile(self + ".testdisk")
	return strings.TrimSpace(string(b))
}
