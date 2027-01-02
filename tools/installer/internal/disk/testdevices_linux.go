//go:build testdevices

package disk

import (
	"os"
	"os/exec"
	"slices"
	"strings"
)

// Test build only: loop devices count as cards ("/dev/loop100,/dev/loop101"), and mounting goes through the test's
// own script. A loop device that was detached while somebody still has a folder of it open stays there until the end
// (autoclear); a real reader is gone at once, so it isn't a card any more.
func init() {
	testDisk = func(name string) bool {
		return strings.HasPrefix(name, "loop") && slices.Contains(strings.Split(testName(), ","), "/dev/"+name) &&
			readLine("/sys/block/"+name+"/loop/autoclear") != "1"
	}
	if s := os.Getenv("MLI_TEST_MOUNT"); s != "" {
		mountCmd = func(dev string) *exec.Cmd { return exec.Command(s, "mount", dev) }
		unmountCmd = func(dev string) *exec.Cmd { return exec.Command(s, "unmount", dev) }
	}
}
