package app

import "golang.org/x/sys/windows"

// OpenBrowser shows the page.
func OpenBrowser(url string) error {
	verb, _ := windows.UTF16PtrFromString("open")
	u, err := windows.UTF16PtrFromString(url)
	if err != nil {
		return err
	}
	return windows.ShellExecute(0, verb, u, nil, nil, windows.SW_SHOWNORMAL)
}

// Alert tells something before there is a page.
func Alert(text string) {
	t, _ := windows.UTF16PtrFromString(text)
	c, _ := windows.UTF16PtrFromString("Magic Lantern Webcam")
	windows.MessageBox(0, t, c, windows.MB_OK|windows.MB_ICONWARNING)
}
