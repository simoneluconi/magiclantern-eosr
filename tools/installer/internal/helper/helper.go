// Package helper does the one thing that needs administrator rights: writing or removing flags in the first
// sectors of one card. The program starts itself again with this job; the job trusts nothing it is told except
// which card is meant, and checks everything again by itself.
package helper

import (
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"os"
	"regexp"
	"strconv"
	"strings"

	"mlinstaller/internal/bootsector"
	"mlinstaller/internal/disk"
	"mlinstaller/internal/mlfiles"
)

// Request is the whole job.
type Request struct {
	Device string
	FS     string
	Serial string
	Size   int64
	Offset int64
	Set    []bootsector.Flag
	Clear  []bootsector.Flag
	// SHA-256 of the autoexec.bin that must be on the card before BOOTDISK is set
	Autoexec string
	Dir      string // where the backup and the result go; belongs to the user
	Name     string // their name, without extension
	Owner    int    // the user's number, on macOS and Linux
	own      bool   // in the program itself, not in the helper: nobody else's rights are used
}

// Result codes.
const (
	OK          = "ok"        // written and read back
	Unchanged   = "unchanged" // everything was already right: nothing written
	BadRequest  = "bad-request"
	Refused     = "refused" // Detail has the reason, one of the disk package's
	NotFound    = "card-gone"
	Changed     = "card-changed" // not the card the user chose
	NoAutoexec  = "no-autoexec"
	NotReadable = "bad-boot-sector"
	Busy        = "busy"
	Denied      = "denied"
	Declined    = "declined"
	WriteFailed = "write-failed"  // the old sectors are back in place
	Damaged     = "write-damaged" // and putting the old ones back failed too
)

// Result is the answer.
type Result struct {
	Code    string
	Detail  string
	Sectors []int // written
	Backup  string
}

var (
	reDevice = regexp.MustCompile(`^([A-Z]:|/dev/[a-z0-9]+)$`)
	reSerial = regexp.MustCompile(`^[0-9A-Fa-f-]{4,40}$`)
	reHash   = regexp.MustCompile(`^([0-9a-f]{64})?$`)
	reName   = regexp.MustCompile(`^[0-9a-z-]{4,60}$`)
)

func has(list []bootsector.Flag, f bootsector.Flag) bool {
	for _, x := range list {
		if x == f {
			return true
		}
	}
	return false
}

func (q Request) valid() bool {
	if !reDevice.MatchString(q.Device) || !reSerial.MatchString(q.Serial) || !reHash.MatchString(q.Autoexec) ||
		!reName.MatchString(q.Name) || q.Dir == "" || q.Size <= 0 || q.Offset <= 0 || q.FS != "FAT32" && q.FS != "exFAT" {
		return false
	}
	for _, f := range q.Set {
		if f != bootsector.Script && f != bootsector.Bootdisk && f != bootsector.EOSDevelop || has(q.Clear, f) {
			return false
		}
	}
	for _, f := range q.Clear {
		if f != bootsector.Script && f != bootsector.Bootdisk && f != bootsector.EOSDevelop {
			return false
		}
	}
	return len(q.Set)+len(q.Clear) > 0
}

// env is what Run uses from outside; the tests replace it with image files.
type env struct {
	find func(string) (disk.Card, error)
	open func(disk.Card) (disk.Raw, error)
	auto func(disk.Card) ([]byte, error)
}

var system = env{disk.Find, disk.OpenRaw, func(c disk.Card) ([]byte, error) {
	if c.Mount == "" {
		return nil, os.ErrNotExist
	}
	f, err := os.Open(c.Mount + string(os.PathSeparator) + mlfiles.AutoexecName)
	if err != nil {
		return nil, err
	}
	defer f.Close()
	return io.ReadAll(io.LimitReader(f, 8<<20))
}}

// Run does the job. It is called in the helper process with administrator rights, and before that in the program
// itself: some systems let a user write to a removable card, and then no password is needed.
func Run(q Request) Result { return run(q, system) }

func run(q Request, e env) Result {
	if !q.valid() {
		return Result{Code: BadRequest}
	}
	c, err := e.find(q.Device)
	if err != nil {
		return Result{Code: NotFound, Detail: err.Error()}
	}
	if r := c.Refuse(); r != "" {
		return Result{Code: Refused, Detail: r}
	}
	if has(q.Set, bootsector.Script) {
		if r := c.RefuseUnlock(); r != "" {
			return Result{Code: Refused, Detail: r}
		}
	}
	if c.FS != q.FS || c.Serial != q.Serial || c.Size != q.Size || c.Offset != q.Offset {
		return Result{Code: Changed}
	}
	if has(q.Set, bootsector.Bootdisk) {
		// with the camera unlocked, a card with BOOTDISK and without autoexec.bin stops it at power-on
		b, err := e.auto(c)
		sum := sha256.Sum256(b)
		if err != nil || hex.EncodeToString(sum[:]) != q.Autoexec || !mlfiles.ReadAutoexec(b).Whole {
			return Result{Code: NoAutoexec}
		}
	}

	raw, err := e.open(c)
	switch {
	case errors.Is(err, disk.ErrBusy):
		return Result{Code: Busy}
	case errors.Is(err, disk.ErrDeclined):
		return Result{Code: Declined}
	case errors.Is(err, disk.ErrDenied), errors.Is(err, os.ErrPermission):
		return Result{Code: Denied}
	case errors.Is(err, disk.ErrNotFound):
		return Result{Code: NotFound}
	case err != nil:
		return Result{Code: WriteFailed, Detail: err.Error()}
	}
	// On a Mac the device is opened by its name after the user has typed the password, and that can take minutes.
	// The name may belong to another card by now. Now that it's open it can't change any more: look again. Elsewhere
	// the serial number in the first sectors tells (serialMatches).
	if !plainSerial(c) {
		if now, err := e.find(q.Device); err != nil || !now.SameAs(c) {
			raw.Close()
			return Result{Code: Changed, Detail: "while asking"}
		}
	}
	r := write(q, c, raw)
	if err := raw.Close(); err != nil && r.Code == OK {
		return Result{Code: WriteFailed, Detail: err.Error(), Backup: r.Backup}
	}
	return r
}

// plainSerial: the serial number as it is in the first sectors. A Mac shows an UUID made from it instead.
func plainSerial(c disk.Card) bool { return len(c.Serial) == 9 }

func serialMatches(c disk.Card, serial uint32) bool {
	if !plainSerial(c) { // compared before and after opening
		return true
	}
	return c.Serial == fmt.Sprintf("%04X-%04X", serial>>16, serial&0xffff)
}

func write(q Request, c disk.Card, raw disk.Raw) Result {
	before := make([]byte, bootsector.AreaSize)
	if _, err := raw.ReadAt(before, 0); err != nil {
		if errors.Is(err, os.ErrPermission) {
			return Result{Code: Denied, Detail: "read"}
		}
		return Result{Code: NotReadable, Detail: err.Error()}
	}
	info, err := bootsector.Parse(before)
	if err != nil {
		return Result{Code: NotReadable, Detail: err.Error()}
	}
	if string(info.FS) != c.FS || !serialMatches(c, info.Serial) || info.Bytes > c.Size {
		return Result{Code: Changed, Detail: "boot sector"}
	}
	after, err := bootsector.Apply(before, q.Set, q.Clear)
	if err != nil {
		return Result{Code: NotReadable, Detail: err.Error()}
	}
	sectors := bootsector.Changed(before, after)
	if len(sectors) == 0 {
		return Result{Code: Unchanged}
	}
	if err := save(q, ".bin", before); err != nil {
		return Result{Code: WriteFailed, Detail: "backup: " + err.Error()}
	}
	r := Result{Code: OK, Sectors: sectors, Backup: q.Name + ".bin"}
	for i, s := range sectors {
		if _, err = raw.WriteAt(after[s*bootsector.Sector:(s+1)*bootsector.Sector], int64(s*bootsector.Sector)); err != nil {
			if i == 0 && errors.Is(err, os.ErrPermission) {
				return Result{Code: Denied, Detail: "write"} // nothing was written
			}
			break
		}
	}
	if err == nil {
		err = raw.Flush()
	}
	if err == nil {
		check := make([]byte, bootsector.AreaSize)
		if _, err = raw.ReadAt(check, 0); err == nil && !bytes.Equal(check, after) {
			err = errors.New("the card doesn't keep what is written")
		}
	}
	if err == nil {
		return r
	}
	// put back what was there
	r.Code, r.Detail = WriteFailed, err.Error()
	back := make([]byte, bootsector.AreaSize)
	for _, s := range sectors {
		raw.WriteAt(before[s*bootsector.Sector:(s+1)*bootsector.Sector], int64(s*bootsector.Sector))
	}
	raw.Flush()
	if _, err := raw.ReadAt(back, 0); err != nil || !bytes.Equal(back, before) {
		r.Code = Damaged
	}
	return r
}

// save writes a new file in the user's folder. With administrator rights this must not be a way to write anywhere
// else: the folder has to belong to the user, the file must not exist, and links are not followed.
func save(q Request, ext string, data []byte) error {
	f, err := create(q, ext)
	if err != nil {
		return err
	}
	return fill(f, data)
}

func create(q Request, ext string) (*os.File, error) {
	root, err := os.OpenRoot(q.Dir)
	if err != nil {
		return nil, err
	}
	defer root.Close()
	if !q.own {
		if err := checkOwner(root, q.Owner); err != nil {
			return nil, err
		}
	}
	f, err := root.OpenFile(q.Name+ext, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0o600)
	if err != nil {
		return nil, err
	}
	giveTo(f, q.Owner)
	return f, nil
}

func fill(f *os.File, data []byte) error {
	_, err := f.Write(data)
	if err == nil {
		err = f.Sync()
	}
	return errors.Join(err, f.Close())
}

// Args is the command line that carries the request to the helper process.
func (q Request) Args() []string {
	join := func(l []bootsector.Flag) string {
		s := make([]string, len(l))
		for i, f := range l {
			s[i] = string(f)
		}
		return strings.Join(s, ",")
	}
	return []string{"--card-helper", "-device", q.Device, "-fs", q.FS, "-serial", q.Serial,
		"-size", strconv.FormatInt(q.Size, 10), "-offset", strconv.FormatInt(q.Offset, 10),
		"-set", join(q.Set), "-clear", join(q.Clear), "-autoexec", q.Autoexec,
		"-dir", q.Dir, "-name", q.Name, "-owner", strconv.Itoa(q.Owner)}
}

// Main is the helper process: args as made by Args, without the first one.
func Main(args []string) int {
	split := func(s string) (l []bootsector.Flag) {
		for _, f := range strings.Split(s, ",") {
			if f != "" {
				l = append(l, bootsector.Flag(f))
			}
		}
		return l
	}
	var q Request
	var set, clear string
	fl := flag.NewFlagSet("card-helper", flag.ContinueOnError)
	fl.SetOutput(io.Discard)
	fl.StringVar(&q.Device, "device", "", "")
	fl.StringVar(&q.FS, "fs", "", "")
	fl.StringVar(&q.Serial, "serial", "", "")
	fl.Int64Var(&q.Size, "size", 0, "")
	fl.Int64Var(&q.Offset, "offset", 0, "")
	fl.StringVar(&set, "set", "", "")
	fl.StringVar(&clear, "clear", "", "")
	fl.StringVar(&q.Autoexec, "autoexec", "", "")
	fl.StringVar(&q.Dir, "dir", "", "")
	fl.StringVar(&q.Name, "name", "", "")
	fl.IntVar(&q.Owner, "owner", -1, "")
	if fl.Parse(args) != nil || fl.NArg() != 0 {
		return 2
	}
	q.Set, q.Clear = split(set), split(clear)
	// the place for the answer first: a job that can't report isn't started
	if !reName.MatchString(q.Name) {
		return 3
	}
	f, err := create(q, ".json")
	if err != nil {
		return 3
	}
	r := Run(q)
	b, _ := json.Marshal(r)
	if fill(f, b) != nil {
		return 3
	}
	if r.Code != OK && r.Code != Unchanged {
		return 1
	}
	return 0
}

// readResult reads what the helper process left; ok is false if there is nothing yet.
func readResult(q Request) (Result, bool) {
	var r Result
	b, err := os.ReadFile(q.Dir + string(os.PathSeparator) + q.Name + ".json")
	if err != nil || json.Unmarshal(b, &r) != nil || r.Code == "" {
		return Result{}, false
	}
	return r, true
}
