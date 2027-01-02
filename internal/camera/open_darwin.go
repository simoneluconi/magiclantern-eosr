package camera

import (
	"errors"
	"runtime"
	"sync"
	"time"
	"unsafe"

	"github.com/ebitengine/purego"
	"github.com/ebitengine/purego/objc"
)

// Mac: the system's own camera service holds every camera that is plugged in. ImageCaptureCore passes our PTP
// operations to it, so nothing has to be taken away from it and there is nothing to install.
//
// Its objects live on the main thread with its run loop: see Main.

const mainThreadTime = 10 * time.Second

var (
	selAlloc, selInit, selRelease, selRetain objc.SEL
	selDevices, selCount, selAt, selUTF8     objc.SEL
	selVendor, selProduct, selSetDelegate    objc.SEL
	selOpenSession, selIsOpen                objc.SEL
	selSendPTP, selData, selBytes, selLength objc.SEL
	selDescription, selResponds, selString   objc.SEL

	classNSData, classNSString objc.Class

	dispatchAsync func(queue, context, work uintptr)
	mainQueue     uintptr
	runWork       uintptr

	browser, delegate objc.ID
	startErr          error
	startOnce         sync.Once

	workMu sync.Mutex
	work   []func()

	opened = make(chan error, 8) // answers to "open the session"
)

func symbols() error {
	icc, err := purego.Dlopen("/System/Library/Frameworks/ImageCaptureCore.framework/ImageCaptureCore", purego.RTLD_NOW|purego.RTLD_GLOBAL)
	if err != nil {
		return err
	}
	_ = icc
	sys, err := purego.Dlopen("/usr/lib/libSystem.B.dylib", purego.RTLD_NOW|purego.RTLD_GLOBAL)
	if err != nil {
		return err
	}
	purego.RegisterLibFunc(&dispatchAsync, sys, "dispatch_async_f")
	if mainQueue, err = purego.Dlsym(sys, "_dispatch_main_q"); err != nil {
		return err
	}
	runWork = purego.NewCallback(func(uintptr) uintptr {
		workMu.Lock()
		var f func()
		if len(work) > 0 {
			f, work = work[0], work[1:]
		}
		workMu.Unlock()
		if f != nil {
			f()
		}
		return 0
	})
	for s, name := range map[*objc.SEL]string{
		&selAlloc: "alloc", &selInit: "init", &selRelease: "release", &selRetain: "retain",
		&selDevices: "devices", &selCount: "count", &selAt: "objectAtIndex:", &selUTF8: "UTF8String",
		&selVendor: "usbVendorID", &selProduct: "usbProductID", &selSetDelegate: "setDelegate:",
		&selOpenSession: "requestOpenSession", &selIsOpen: "hasOpenSession",
		&selSendPTP: "requestSendPTPCommand:outData:completion:", &selData: "dataWithBytes:length:",
		&selBytes: "bytes", &selLength: "length", &selDescription: "localizedDescription",
		&selResponds: "respondsToSelector:", &selString: "stringWithUTF8String:",
	} {
		*s = objc.RegisterName(name)
	}
	classNSData, classNSString = objc.GetClass("NSData"), objc.GetClass("NSString")
	return nil
}

// Main runs the program and, next to it, what the system needs on the main thread. It returns when run does.
func Main(run func()) {
	runtime.LockOSThread()
	cf, err := purego.Dlopen("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation", purego.RTLD_NOW|purego.RTLD_GLOBAL)
	if err != nil {
		startErr = err
		run()
		return
	}
	var loop func(mode uintptr, seconds float64, once bool) int32
	purego.RegisterLibFunc(&loop, cf, "CFRunLoopRunInMode")
	mode, err := purego.Dlsym(cf, "kCFRunLoopDefaultMode")
	if err != nil {
		startErr = err
		run()
		return
	}
	startErr = symbols()
	end := make(chan bool)
	go func() { run(); close(end) }()
	for {
		select {
		case <-end:
			return
		default:
		}
		if loop(*(*uintptr)(unsafe.Pointer(mode)), 0.25, false) == 1 { // nothing to wait for yet
			time.Sleep(20 * time.Millisecond)
		}
	}
}

// onMain runs f on the main thread and waits for it.
func onMain(f func()) error {
	done := make(chan bool)
	workMu.Lock()
	work = append(work, func() { f(); close(done) })
	workMu.Unlock()
	dispatchAsync(mainQueue, 0, runWork)
	select {
	case <-done:
		return nil
	case <-time.After(mainThreadTime):
		return errTimeout
	}
}

func nsError(e objc.ID) error {
	if e == 0 {
		return nil
	}
	return errors.New(text(e.Send(selDescription)))
}

func text(s objc.ID) string {
	if s == 0 {
		return ""
	}
	p := objc.Send[*byte](s, selUTF8)
	if p == nil {
		return ""
	}
	n := 0
	for *(*byte)(unsafe.Add(unsafe.Pointer(p), n)) != 0 {
		n++
	}
	return string(unsafe.Slice(p, n))
}

func toData(b []byte) objc.ID {
	if len(b) == 0 {
		return objc.ID(classNSData).Send(selData, uintptr(0), uintptr(0))
	}
	return objc.ID(classNSData).Send(selData, unsafe.Pointer(&b[0]), uintptr(len(b)))
}

func fromData(d objc.ID) []byte {
	if d == 0 {
		return nil
	}
	n := objc.Send[uintptr](d, selLength)
	if n == 0 {
		return nil
	}
	return append([]byte(nil), unsafe.Slice(objc.Send[*byte](d, selBytes), n)...)
}

// listen starts the search for cameras.
func listen() error {
	if startErr != nil {
		return startErr
	}
	nothing1 := func(objc.ID, objc.SEL, objc.ID) {}
	nothing2 := func(objc.ID, objc.SEL, objc.ID, objc.ID) {}
	more := func(objc.ID, objc.SEL, objc.ID, objc.ID, bool) {}
	forItem := func(objc.ID, objc.SEL, objc.ID, objc.ID, objc.ID, objc.ID) {}
	m := func(name string, f any) objc.MethodDef { return objc.MethodDef{Cmd: objc.RegisterName(name), Fn: f} }
	var protocols []*objc.Protocol
	for _, n := range []string{"ICDeviceBrowserDelegate", "ICDeviceDelegate", "ICCameraDeviceDelegate"} {
		if p := objc.GetProtocol(n); p != nil {
			protocols = append(protocols, p)
		}
	}
	class, err := objc.RegisterClass("MLWebcamDelegate", objc.GetClass("NSObject"), protocols, nil, []objc.MethodDef{
		m("deviceBrowser:didAddDevice:moreComing:", more),
		m("deviceBrowser:didRemoveDevice:moreGoing:", more),
		m("didRemoveDevice:", nothing1),
		m("device:didOpenSessionWithError:", func(_ objc.ID, _ objc.SEL, _, e objc.ID) {
			select {
			case opened <- nsError(e):
			default:
			}
		}),
		m("device:didCloseSessionWithError:", nothing2),
		m("deviceDidBecomeReady:", nothing1),
		m("device:didEncounterError:", nothing2),
		m("deviceDidBecomeReadyWithCompleteContentCatalog:", nothing1),
		m("cameraDevice:didAddItems:", nothing2),
		m("cameraDevice:didRemoveItems:", nothing2),
		m("cameraDevice:didRenameItems:", nothing2),
		m("cameraDevice:didReceivePTPEvent:", nothing2),
		m("cameraDevice:didReceiveThumbnail:forItem:error:", forItem),
		m("cameraDevice:didReceiveMetadata:forItem:error:", forItem),
		m("cameraDeviceDidChangeCapability:", nothing1),
		m("cameraDeviceDidRemoveAccessRestriction:", nothing1),
		m("cameraDeviceDidEnableAccessRestriction:", nothing1),
	})
	if err != nil {
		return err
	}
	delegate = objc.ID(class).Send(selAlloc).Send(selInit)
	b := objc.GetClass("ICDeviceBrowser")
	if b == 0 || delegate == 0 {
		return errors.New("this Mac has no camera service")
	}
	browser = objc.ID(b).Send(selAlloc).Send(selInit)
	browser.Send(selSetDelegate, delegate)
	browser.Send(objc.RegisterName("setBrowsedDeviceTypeMask:"), uintptr(0x1|0x100)) // cameras, connected to this Mac
	browser.Send(objc.RegisterName("start"))
	return nil
}

type icc struct {
	dev objc.ID
	id  uint32
}

func open() (Conn, error) {
	var err error
	startOnce.Do(func() {
		if startErr == nil {
			if e := onMain(func() { startErr = listen() }); e != nil {
				startErr = e
			}
			time.Sleep(time.Second) // the first answers of the service
		}
	})
	if startErr != nil {
		return nil, startErr
	}
	var dev objc.ID
	err = ErrNone
	if e := onMain(func() {
		list := browser.Send(selDevices)
		if list == 0 {
			return
		}
		var found []objc.ID
		var products []int
		for i := range objc.Send[uintptr](list, selCount) {
			d := list.Send(selAt, i)
			if objc.Send[bool](d, selResponds, selVendor) && objc.Send[int32](d, selVendor) == Vendor {
				found, products = append(found, d), append(products, int(objc.Send[int32](d, selProduct)))
			}
		}
		if i := pick(products); i >= 0 {
			d := found[i]
			if !objc.Send[bool](d, selResponds, selSendPTP) {
				err = errors.New("this macOS is too old: 11 or later is needed")
				return
			}
			dev, err = d.Send(selRetain), nil
			for len(opened) > 0 {
				<-opened
			}
			dev.Send(selSetDelegate, delegate)
			if objc.Send[bool](dev, selIsOpen) {
				opened <- nil
			} else {
				dev.Send(selOpenSession)
			}
			return
		}
	}); e != nil {
		return nil, e
	}
	if err != nil {
		return nil, err
	}
	c := &icc{dev: dev}
	select {
	case err = <-opened:
	case <-time.After(answerTime):
		err = ErrBusy
	}
	if err != nil {
		c.Close()
		return nil, err
	}
	return c, nil
}

// Close leaves the session to the system, which keeps it as long as it wants: see Camera.Local.
func (c *icc) Close() {
	onMain(func() {
		c.dev.Send(selSetDelegate, objc.ID(0))
		c.dev.Send(selRelease)
	})
}

func (c *icc) Do(op uint16, params []uint32, send []byte, receive bool) (Reply, error) {
	type result struct {
		data, answer []byte
		err          error
	}
	c.id++
	cmd := container(kindCommand, op, c.id, params, nil)
	got := make(chan result, 1)
	var block objc.Block
	if err := onMain(func() {
		block = objc.NewBlock(func(_ objc.Block, data, answer, e objc.ID) {
			got <- result{fromData(data), fromData(answer), nsError(e)}
		})
		c.dev.Send(selSendPTP, toData(cmd), toData(send), block)
	}); err != nil {
		return Reply{}, err
	}
	var r result
	select {
	case r = <-got:
		block.Release()
	case <-time.After(answerTime):
		return Reply{}, errTimeout // the block stays: the answer may still come
	}
	return decode(op, r.data, r.answer, r.err)
}

func CanAllow() bool { return false }
func Allow() error   { return nil }
