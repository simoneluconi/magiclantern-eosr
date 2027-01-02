package helper

import (
	"context"
	"errors"
	"syscall"
	"unsafe"

	"golang.org/x/sys/windows"
)

const firstAsk = false

var (
	shellExecuteEx      = windows.NewLazySystemDLL("shell32.dll").NewProc("ShellExecuteExW")
	getForegroundWindow = windows.NewLazySystemDLL("user32.dll").NewProc("GetForegroundWindow")
)

// SHELLEXECUTEINFOW
type shellExecuteInfo struct {
	size         uint32
	mask         uint32
	hwnd         uintptr
	verb         *uint16
	file         *uint16
	parameters   *uint16
	directory    *uint16
	show         int32
	instApp      uintptr
	idList       uintptr
	class        *uint16
	keyClass     uintptr
	hotKey       uint32
	iconOrScreen uintptr
	process      windows.Handle
}

// elevated starts this program again with the "Do you want to allow this app to make changes" window.
func elevated(ctx context.Context, self string, args []string) error {
	line := ""
	for i, a := range args {
		if i > 0 {
			line += " "
		}
		line += syscall.EscapeArg(a)
	}
	str := func(s string) *uint16 { p, _ := windows.UTF16PtrFromString(s); return p }
	// The window of the browser the user is looking at: without it the question may stay behind, as a blinking
	// button in the taskbar
	fg, _, _ := getForegroundWindow.Call()
	in := shellExecuteInfo{
		mask: 0x40 | 0x400, // SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI
		hwnd: fg, verb: str("runas"), file: str(self), parameters: str(line),
	}
	in.size = uint32(unsafe.Sizeof(in))
	if ok, _, err := shellExecuteEx.Call(uintptr(unsafe.Pointer(&in))); ok == 0 {
		if errors.Is(err, windows.ERROR_CANCELLED) {
			return errDeclined
		}
		return err
	}
	if in.process == 0 {
		return nil
	}
	defer windows.CloseHandle(in.process)
	for ctx.Err() == nil {
		if ev, err := windows.WaitForSingleObject(in.process, 200); err != nil || ev != uint32(windows.WAIT_TIMEOUT) {
			return nil
		}
	}
	return ctx.Err()
}
