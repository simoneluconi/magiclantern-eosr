package app

import (
	"os"
	"os/exec"
	"regexp"
	"time"
)

func systemVersion() string {
	b, _ := os.ReadFile("/etc/os-release")
	if m := regexp.MustCompile(`(?m)^PRETTY_NAME="?([^"\n]*)`).FindSubmatch(b); m != nil {
		return string(m[1])
	}
	return ""
}

// OpenBrowser shows the page. xdg-open sometimes becomes the browser itself and stays: it's only waited for as long as
// an error would take.
func OpenBrowser(url string) error {
	cmd := exec.Command("xdg-open", url)
	if err := cmd.Start(); err != nil {
		return err
	}
	ended := make(chan error, 1)
	go func() { ended <- cmd.Wait() }()
	select {
	case err := <-ended:
		return err
	case <-time.After(5 * time.Second):
		return nil
	}
}

// Alert tells something before there is a page.
func Alert(text string) { os.Stderr.WriteString(text + "\n") }
