package app

import "os/exec"

// OpenBrowser shows the page.
func OpenBrowser(url string) error { return exec.Command("/usr/bin/open", url).Run() }

// Alert tells something before there is a page.
func Alert(text string) {
	exec.Command("/usr/bin/osascript", "-e", "on run a", "-e", `display alert "Magic Lantern Webcam" message (item 1 of a)`, "-e", "end run", text).Run()
}
