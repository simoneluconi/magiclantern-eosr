package camera

import (
	"fmt"
	"strconv"
	"strings"
	"syscall"
	"unsafe"

	"golang.org/x/sys/windows"
)

// Windows: its own camera driver (WPD / MTP) passes our operations on, so there is nothing to install. The interfaces
// are COM ones, called by their place in the table. All of it runs in the goroutine that called Open, which must keep
// its thread (runtime.LockOSThread).

type guid = windows.GUID

type key struct {
	fmt guid
	id  uint32
}

func mustGUID(s string) guid {
	g, err := windows.GUIDFromString("{" + s + "}")
	if err != nil {
		panic(err)
	}
	return g
}

var (
	classManager = mustGUID("0af10cec-2ecd-4b92-9581-34f6ae0637f3")
	iidManager   = mustGUID("a1567595-4c2f-4574-a6fa-ecef917b9a40")
	classDevice  = mustGUID("f7c0039a-4762-488a-b4b3-760ef9a1ba9b") // the free threaded one
	iidDevice    = mustGUID("625e2df8-6392-4cf0-9ad1-3cfa5f17775c")
	classValues  = mustGUID("0c15d503-d017-47ce-9016-7b3f978721cc")
	iidValues    = mustGUID("6848f6f2-3155-4f86-b6f5-263eeeab3143")
	classList    = mustGUID("08a99e2f-6d6d-4b80-af5a-baf2bcbe4cb9")
	iidList      = mustGUID("89b2e422-4f1b-4316-bcef-a44afea83eb3")

	common = mustGUID("f0422a9c-5dc8-4440-b5bd-5df28835658a")
	mtp    = mustGUID("4d545058-1a2e-4106-a357-771e0819fc56")
	client = mustGUID("204d9f0c-2292-4080-9f42-40664e70f859")

	createInstance = windows.NewLazySystemDLL("ole32.dll").NewProc("CoCreateInstance")
)

// places in the tables
const (
	release = 2

	managerGetDevices = 3

	deviceOpen = 3
	deviceSend = 4
	deviceEnd  = 8

	valuesSetString = 7
	valuesGetString = 8
	valuesSetUint   = 9
	valuesGetUint   = 10
	valuesGetError  = 20
	valuesSetGUID   = 27
	valuesSetBuffer = 29
	valuesGetBuffer = 30
	valuesSetList   = 33
	valuesGetList   = 34

	listCount = 3
	listAt    = 4
	listAdd   = 5
)

// commands and properties of the MTP pass-through
const (
	cmdNoData = 12
	cmdRead   = 13
	cmdWrite  = 14
	cmdGet    = 15
	cmdPut    = 16
	cmdEnd    = 17

	pCode     = 1001
	pParams   = 1002
	pResponse = 1003
	pAnswers  = 1004
	pContext  = 1006
	pTotal    = 1007
	pToRead   = 1008
	pRead     = 1009
	pToWrite  = 1010
	pData     = 1012
)

type object uintptr

type hresult uint32

func (h hresult) Error() string { return fmt.Sprintf("Windows error %08X", uint32(h)) }

func (o object) call(at int, args ...uintptr) error {
	table := (*[64]uintptr)(unsafe.Pointer(*(*uintptr)(unsafe.Pointer(o))))
	r, _, _ := syscall.SyscallN(table[at], append([]uintptr{uintptr(o)}, args...)...)
	if int32(r) < 0 {
		return hresult(uint32(r))
	}
	return nil
}

func (o object) free() {
	if o != 0 {
		o.call(release)
	}
}

func create(class, iid *guid) (object, error) {
	var o object
	r, _, _ := createInstance.Call(ptr(class), 0, 1, ptr(iid), ptr(&o))
	if int32(r) < 0 {
		return 0, hresult(uint32(r))
	}
	return o, nil
}

// What Windows gets the address of stays alive and in its place until the operation is over.
var kept []any

func ptr[T any](p *T) uintptr {
	kept = append(kept, p)
	return uintptr(unsafe.Pointer(p))
}

func letKept() {
	clear(kept)
	kept = kept[:0]
}

func (o object) setString(k key, s string) {
	w, _ := windows.UTF16PtrFromString(s)
	o.call(valuesSetString, ptr(&k), ptr(w))
}
func (o object) setUint(k key, v uint32) { o.call(valuesSetUint, ptr(&k), uintptr(v)) }
func (o object) getUint(k key) (v uint32) {
	o.call(valuesGetUint, ptr(&k), ptr(&v))
	return v
}

type wpd struct {
	dev  object
	pad  []byte // the buffer that goes in with each request for data; its content doesn't matter
	data []byte
}

func open() (Conn, error) {
	defer letKept()
	// the multithreaded kind; "already done" is no error
	if err := windows.CoInitializeEx(0, windows.COINIT_MULTITHREADED); err != nil && err != syscall.Errno(1) {
		if e, ok := err.(syscall.Errno); !ok || e != 0x80010106 {
			return nil, err
		}
	}
	m, err := create(&classManager, &iidManager)
	if err != nil {
		return nil, err
	}
	defer m.free()
	var n uint32
	if err := m.call(managerGetDevices, 0, ptr(&n)); err != nil {
		return nil, err
	}
	if n == 0 {
		return nil, missing()
	}
	ids := make([]*uint16, n)
	if err := m.call(managerGetDevices, ptr(&ids[0]), ptr(&n)); err != nil {
		return nil, err
	}
	var found []string
	var products []int
	for _, p := range ids[:min(int(n), len(ids))] {
		if p == nil {
			continue
		}
		s := strings.ToLower(windows.UTF16PtrToString(p))
		windows.CoTaskMemFree(unsafe.Pointer(p))
		if _, rest, ok := strings.Cut(s, fmt.Sprintf("vid_%04x&pid_", Vendor)); ok && len(rest) >= 4 {
			if n, err := strconv.ParseInt(rest[:4], 16, 32); err == nil {
				found, products = append(found, s), append(products, int(n))
			}
		}
	}
	i := pick(products)
	if i < 0 {
		return nil, missing()
	}
	info, err := create(&classValues, &iidValues)
	if err != nil {
		return nil, err
	}
	defer info.free()
	info.setString(key{client, 2}, "Magic Lantern Webcam")
	info.setUint(key{client, 3}, 1)
	info.setUint(key{client, 9}, windows.GENERIC_READ|windows.GENERIC_WRITE)
	dev, err := create(&classDevice, &iidDevice)
	if err != nil {
		return nil, err
	}
	w, _ := windows.UTF16PtrFromString(found[i])
	if err := dev.call(deviceOpen, ptr(w), uintptr(info)); err != nil {
		dev.free()
		if err == hresult(0x80070005) || err == hresult(0x80070020) || err == hresult(0x800700aa) {
			return nil, ErrBusy
		}
		return nil, err
	}
	return &wpd{dev: dev}, nil
}

func (c *wpd) Close() {
	c.dev.call(deviceEnd)
	c.dev.free()
}

// command makes the request for the driver; fill adds to it.
func (c *wpd) command(id uint32, fill func(object)) (object, error) {
	v, err := create(&classValues, &iidValues)
	if err != nil {
		return 0, err
	}
	defer v.free()
	k := key{common, 1001}
	v.call(valuesSetGUID, ptr(&k), ptr(&mtp))
	v.setUint(key{common, 1002}, id)
	fill(v)
	var r object
	if err := c.dev.call(deviceSend, 0, uintptr(v), ptr(&r)); err != nil {
		return 0, err
	}
	var failed int32
	k = key{common, 1003}
	if r.call(valuesGetError, ptr(&k), ptr(&failed)) == nil && failed < 0 {
		r.free()
		return 0, hresult(uint32(failed))
	}
	return r, nil
}

type propVariant struct {
	kind uint16
	_    [3]uint16
	v    uint32
	_    uint32
	_    uint64
}

func (c *wpd) Do(op uint16, params []uint32, send []byte, receive bool) (Reply, error) {
	defer letKept()
	start := func(v object) {
		v.setUint(key{mtp, pCode}, uint32(op))
		l, err := create(&classList, &iidList)
		if err != nil {
			return
		}
		for _, p := range params {
			a := propVariant{kind: 19, v: p}
			l.call(listAdd, ptr(&a))
		}
		k := key{mtp, pParams}
		v.call(valuesSetList, ptr(&k), uintptr(l))
		l.free()
	}
	if send == nil && !receive {
		r, err := c.command(cmdNoData, start)
		if err != nil {
			return Reply{}, err
		}
		return answer(r), nil
	}
	first := uint32(cmdRead)
	if send != nil {
		first = cmdWrite
	}
	r, err := c.command(first, func(v object) {
		start(v)
		if send != nil {
			v.setUint(key{mtp, pTotal}, uint32(len(send)))
		}
	})
	if err != nil {
		return Reply{}, err
	}
	total := 0
	if receive {
		total = int(r.getUint(key{mtp, pTotal}))
	}
	var text *uint16
	k := key{mtp, pContext}
	err = r.call(valuesGetString, ptr(&k), ptr(&text))
	r.free()
	if err != nil {
		return Reply{}, err
	}
	context := windows.UTF16PtrToString(text)
	windows.CoTaskMemFree(unsafe.Pointer(text))

	if total > maxAnswer {
		return Reply{}, fmt.Errorf("an answer of %d bytes", total)
	}
	data := c.data[:0]
	for len(data) < total {
		want := total - len(data)
		if len(c.pad) < want {
			c.pad = make([]byte, want+want/2)
		}
		r, err := c.command(cmdGet, func(v object) {
			v.setString(key{mtp, pContext}, context)
			k := key{mtp, pData}
			v.call(valuesSetBuffer, ptr(&k), ptr(&c.pad[0]), uintptr(want))
			v.setUint(key{mtp, pToRead}, uint32(want))
		})
		if err != nil {
			return Reply{}, err
		}
		var b *byte
		var n uint32
		k := key{mtp, pData}
		err = r.call(valuesGetBuffer, ptr(&k), ptr(&b), ptr(&n))
		if m := r.getUint(key{mtp, pRead}); m > 0 {
			n = min(n, m)
		}
		r.free()
		if err != nil {
			return Reply{}, err
		}
		if n = min(n, uint32(want)); n > 0 {
			data = append(data, unsafe.Slice(b, n)...)
		}
		windows.CoTaskMemFree(unsafe.Pointer(b))
		if n == 0 {
			break
		}
	}
	if send != nil && len(send) > 0 {
		r, err := c.command(cmdPut, func(v object) {
			v.setString(key{mtp, pContext}, context)
			v.setUint(key{mtp, pToWrite}, uint32(len(send)))
			k := key{mtp, pData}
			v.call(valuesSetBuffer, ptr(&k), ptr(&send[0]), uintptr(len(send)))
		})
		if err != nil {
			return Reply{}, err
		}
		r.free()
	}
	r, err = c.command(cmdEnd, func(v object) { v.setString(key{mtp, pContext}, context) })
	if err != nil {
		return Reply{}, err
	}
	c.data = data
	a := answer(r)
	a.Data = data
	return a, nil
}

func answer(r object) Reply {
	defer r.free()
	a := Reply{Code: uint16(r.getUint(key{mtp, pResponse}))}
	var l object
	k := key{mtp, pAnswers}
	if r.call(valuesGetList, ptr(&k), ptr(&l)) != nil || l == 0 {
		return a
	}
	defer l.free()
	var n uint32
	l.call(listCount, ptr(&n))
	for i := range min(n, 5) {
		var v propVariant
		l.call(listAt, uintptr(i), ptr(&v))
		a.Params = append(a.Params, v.v)
	}
	return a
}

// missing looks why there is no camera: maybe one is plugged in, and Windows' driver couldn't start it. That happens
// after a change of port with the camera on.
func missing() error {
	list, err := windows.SetupDiGetClassDevsEx(nil, "USB", 0, windows.DIGCF_PRESENT|windows.DIGCF_ALLCLASSES, 0, "")
	if err != nil {
		return ErrNone
	}
	defer list.Close()
	for i := 0; ; i++ {
		d, err := list.EnumDeviceInfo(i)
		if err != nil {
			return ErrNone
		}
		id, err := list.DeviceInstanceID(d)
		if err != nil || !strings.HasPrefix(strings.ToLower(id), fmt.Sprintf(`usb\vid_%04x&pid_`, Vendor)) {
			continue
		}
		var state, problem uint32
		if windows.CM_Get_DevNode_Status(&state, &problem, d.DevInst, 0) == nil && state&windows.DN_HAS_PROBLEM != 0 {
			return ErrStuck
		}
	}
}

func CanAllow() bool { return false }
func Allow() error   { return nil }
