package camera

import (
	"bytes"
	"errors"
	"testing"
	"time"

	"github.com/ebitengine/purego/objc"
)

// What can be checked of the Mac's camera service without a camera.
func TestCameraService(t *testing.T) {
	for range 3 {
		if c, err := open(); !errors.Is(err, ErrNone) && !errors.Is(err, ErrOther) {
			if err == nil {
				c.Close()
				t.Skip("there is a camera")
			}
			t.Fatal(err)
		}
		time.Sleep(300 * time.Millisecond)
	}
	if browser == 0 || delegate == 0 {
		t.Fatal("no browser")
	}
	class := objc.ID(objc.GetClass("ICCameraDevice"))
	has := objc.RegisterName("instancesRespondToSelector:")
	for name, sel := range map[string]objc.SEL{"vendor": selVendor, "product": selProduct, "delegate": selSetDelegate, "open": selOpenSession,
		"close": selCloseSession, "is open": selIsOpen, "PTP": selSendPTP} {
		if !objc.Send[bool](class, has, sel) {
			t.Error("this macOS has no", name)
		}
	}
	for _, name := range []string{"device:didOpenSessionWithError:", "didRemoveDevice:", "cameraDevice:didReceivePTPEvent:", "deviceBrowser:didAddDevice:moreComing:"} {
		if !objc.Send[bool](delegate, selResponds, objc.RegisterName(name)) {
			t.Error("the delegate has no", name)
		}
	}
}

func TestDataAndBlocks(t *testing.T) {
	b := bytes.Repeat([]byte{1, 2, 3}, 1000)
	got := make(chan []byte, 2)
	// the system calls the block: on this thread, and on one of its own
	if err := onMain(func() {
		list := objc.ID(objc.GetClass("NSArray")).Send(objc.RegisterName("arrayWithObject:"), toData(b))
		block := objc.NewBlock(func(_ objc.Block, d objc.ID, i, stop uintptr) { got <- fromData(d) })
		list.Send(objc.RegisterName("enumerateObjectsUsingBlock:"), block)
		block.Release()
		queue := objc.ID(objc.GetClass("NSOperationQueue")).Send(selAlloc).Send(selInit)
		queue.Send(objc.RegisterName("addOperationWithBlock:"), objc.NewBlock(func(objc.Block) { got <- b }))
	}); err != nil {
		t.Fatal(err)
	}
	for range 2 {
		select {
		case x := <-got:
			if !bytes.Equal(x, b) {
				t.Fatal("the data changed")
			}
		case <-time.After(5 * time.Second):
			t.Fatal("the block wasn't called")
		}
	}
	onMain(func() {
		if d := toData(nil); d == 0 || fromData(d) != nil {
			t.Error("empty data")
		}
		e := objc.ID(objc.GetClass("NSError")).Send(objc.RegisterName("errorWithDomain:code:userInfo:"),
			objc.ID(classNSString).Send(selString, "ML"), 5, objc.ID(0))
		if err := nsError(e); err == nil || err.Error() == "" {
			t.Error("no text of an error", err)
		}
	})
}
