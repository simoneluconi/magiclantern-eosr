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
	got := make(chan []byte, 1)
	if err := onMain(func() {
		block := objc.NewBlock(func(_ objc.Block, a, c, e objc.ID) {
			if c != 0 || nsError(e) != nil {
				got <- nil
				return
			}
			got <- fromData(a)
		})
		defer block.Release()
		if _, err := objc.InvokeBlock[objc.ID](block, toData(b), objc.ID(0), objc.ID(0)); err != nil {
			t.Error(err)
		}
	}); err != nil {
		t.Fatal(err)
	}
	if !bytes.Equal(<-got, b) {
		t.Fatal("the data changed")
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
