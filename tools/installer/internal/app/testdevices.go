//go:build testdevices

package app

import (
	"errors"
	"os"
	"strings"
	"time"

	"mlinstaller/cameras"
	"mlinstaller/internal/mlfiles"
)

// Test build only: another address instead of GitHub, and a stop in the middle of a copy. MLI_TEST_FAULT names a
// file with the step to stop at; the file is removed when it happens.
func init() {
	if api := os.Getenv("MLI_TEST_API"); api != "" {
		mlfiles.API, mlfiles.DownloadPrefix = func(*cameras.Port) string { return api }, api+"/"
	}
	updates = os.Getenv("MLI_TEST_API") != "" // never from the real releases
	if s := os.Getenv("MLI_TEST_SYSTEM"); s != "" {
		pageSystem = s // the texts of another system, for pictures of every screen
	}
	if name := os.Getenv("MLI_TEST_FAULT"); name != "" {
		fault = func(step string) error {
			b, err := os.ReadFile(name)
			if strings.TrimSpace(string(b)) == "each" { // wait at every step until the test has looked at the card
				os.WriteFile(name+".tmp", []byte(step), 0o600)
				os.Rename(name+".tmp", name+".paused")
				for {
					if _, err := os.Stat(name + ".paused"); err != nil {
						return nil
					}
					time.Sleep(5 * time.Millisecond)
				}
			}
			if want := strings.TrimSpace(string(b)); err != nil || want == "" || !strings.HasPrefix(step, want) {
				return nil
			}
			os.Remove(name)
			return errors.New("test: card pulled at " + step)
		}
	}
}
