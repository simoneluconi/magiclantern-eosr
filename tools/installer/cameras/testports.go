//go:build testdevices

package cameras

import (
	"embed"
	"io/fs"
	"os"
)

//go:embed testports
var testPorts embed.FS

// Test build only, with MLI_TEST_CAMERAS set: a camera that doesn't exist, with two firmwares and nothing to unlock.
func init() {
	if os.Getenv("MLI_TEST_CAMERAS") == "" {
		return
	}
	sub, err := fs.Sub(testPorts, "testports")
	if err == nil {
		var more []*Port
		if more, err = Load(sub); err == nil {
			All = append(All, more...)
			return
		}
	}
	panic(err)
}
