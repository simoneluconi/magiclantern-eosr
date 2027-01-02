package app

import (
	"os/exec"
	"strings"
)

func systemVersion() string {
	b, _ := exec.Command("/usr/bin/sw_vers", "-productVersion").Output()
	return strings.TrimSpace(string(b))
}

// OpenBrowser shows the page.
func OpenBrowser(url string) error { return exec.Command("/usr/bin/open", url).Run() }

// Alert tells something before there is a page.
func Alert(text string) {
	exec.Command("/usr/bin/osascript", "-e", "on run a", "-e", `display alert "Magic Lantern card installer" message (item 1 of a)`, "-e", "end run", text).Run()
}
