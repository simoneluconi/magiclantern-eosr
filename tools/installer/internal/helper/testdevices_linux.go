//go:build testdevices

package helper

import "os"

// Test build only: the test's own way to become root.
func init() {
	if s := os.Getenv("MLI_TEST_PKEXEC"); s != "" {
		pkexec = s
	}
}
