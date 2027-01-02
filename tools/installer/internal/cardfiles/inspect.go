// Package cardfiles works on the files of a card, without any special right: what is on it, copying a release to
// it so that it can start the camera at every moment, and the small script that unlocks the camera.
package cardfiles

import (
	"encoding/json"
	"errors"
	"io/fs"
	"os"
	"path/filepath"
	"strings"
	"time"

	"mlinstaller/cameras"
	"mlinstaller/internal/disk"
	"mlinstaller/internal/mlfiles"
)

// Kind is what a card is for us.
type Kind string

const (
	Plain      Kind = "plain"      // nothing of Magic Lantern
	Ready      Kind = "ml"         // Magic Lantern for a camera we know, whole
	Unfinished Kind = "unfinished" // an installation or update stopped in the middle
	Broken     Kind = "broken"     // parts of Magic Lantern, but autoexec.bin is missing or damaged
	Other      Kind = "other"      // Magic Lantern for another camera or firmware
)

// State is what is on a card.
type State struct {
	Kind         Kind
	Port         *cameras.Port // for which camera and firmware, or nil if nothing tells
	Autoexec     mlfiles.Autoexec
	FlagsOn      string // serial of the file system on which this program has verified the flags
	NeedFlags    bool   // this program wanted to write the flags and couldn't yet
	RanBefore    bool   // Magic Lantern has saved its settings here: this card has started it
	Bootflag     string // result of the unlock script: "", "ok", "mismatch", "partial"
	Script       bool   // the unlock script is on the card
	CameraFormat bool   // has a DCIM folder
	Empty        bool   // no photos or other files of the user
	Photos       int    // files in DCIM, counted up to MaxPhotos
}

// MaxPhotos: counting more would only take time.
const MaxPhotos = 2000

// marker is a small file of this program on the card.
type marker struct {
	About     string `json:"about"`
	State     string `json:"state"` // "updating" or "complete"
	Port      string `json:"port,omitempty"`
	Version   string `json:"version,omitempty"`
	FlagsOn   string `json:"flags_on,omitempty"`
	NeedFlags bool   `json:"need_flags,omitempty"`
}

const (
	markerName = "ML/installer.json"
	stageName  = "ML/INSTALL.TMP"
	autoexec   = mlfiles.AutoexecName
	maxRead    = 8 << 20
)

func path(root, name string) string { return filepath.Join(root, filepath.FromSlash(name)) }

func exists(p string) bool { _, err := os.Lstat(p); return err == nil }

func readMarker(root string) (marker, bool) {
	var m marker
	b, err := os.ReadFile(path(root, markerName))
	return m, err == nil && json.Unmarshal(b, &m) == nil
}

func writeMarker(root string, m marker) error {
	m.About = "Written by the Magic Lantern card installer. It is safe to delete."
	b, _ := json.MarshalIndent(m, "", "  ")
	return writeSwap(path(root, markerName), append(b, '\n'))
}

// writeSwap writes a file under another name and then puts it in place, so that it is never half written.
func writeSwap(p string, data []byte) error {
	tmp := filepath.Join(filepath.Dir(p), "INSTALL.NEW")
	if err := writeFile(tmp, data); err != nil {
		return err
	}
	return replace(tmp, p)
}

func writeFile(p string, data []byte) error {
	f, err := os.OpenFile(p, os.O_WRONLY|os.O_CREATE|os.O_TRUNC, 0o666)
	if err != nil {
		return err
	}
	if _, err = f.Write(data); err == nil {
		err = f.Sync()
	}
	return errors.Join(err, f.Close())
}

func replace(from, to string) error {
	if st, err := os.Lstat(to); err == nil && st.Mode().Perm()&0o200 == 0 {
		os.Chmod(to, 0o666) // a read-only mark would stop the rename on Windows
	}
	return patient(func() error { return os.Rename(from, to) })
}

func remove(p string) error {
	return patient(func() error {
		if err := os.Remove(p); err != nil && !errors.Is(err, os.ErrNotExist) {
			return err
		}
		return nil
	})
}

var patience = 10 * time.Second // shorter in the tests

// patient tries again while another program, usually the antivirus, has the file open.
func patient(f func() error) error {
	for end := time.Now().Add(patience); ; time.Sleep(200 * time.Millisecond) {
		err := f()
		if err == nil || !disk.InUse(err) {
			return err
		}
		if time.Now().After(end) {
			return errors.Join(disk.ErrBusy, err)
		}
	}
}

// Inspect looks at a card. An error means that its files can't be read at all.
func Inspect(root string) (State, error) {
	s := State{Kind: Plain, Empty: true}
	top, err := os.ReadDir(root)
	if err != nil {
		return s, err
	}
	for _, e := range top {
		switch name := strings.ToLower(e.Name()); {
		case name == "dcim":
			s.CameraFormat = true
			if s.Photos = photos(filepath.Join(root, e.Name())); s.Photos > 0 {
				s.Empty = false
			}
		case name == "ml", name == autoexec, name == "misc", name == "system volume information",
			unlockFile(name), strings.HasPrefix(name, "."):
		default:
			s.Empty = false
		}
	}
	script := scriptOn(root)
	s.Script = script != nil
	for _, p := range cameras.All {
		if p.Unlock != nil && s.Bootflag == "" && (script == nil || script == p) {
			if s.Bootflag = readAnswer(root, p); s.Bootflag != "" && script == nil {
				script = p
			}
		}
	}

	var auto []byte
	if st, err := os.Stat(path(root, autoexec)); err == nil && st.Mode().IsRegular() && st.Size() < maxRead {
		auto, _ = os.ReadFile(path(root, autoexec))
	}
	s.Autoexec = mlfiles.ReadAutoexec(auto)
	if list, err := os.ReadDir(path(root, "ML/SETTINGS")); err == nil {
		s.RanBefore = len(list) > 0
	}
	m, hasMarker := readMarker(root)
	if hasMarker {
		s.FlagsOn, s.NeedFlags = m.FlagsOn, m.NeedFlags
	}
	// Whose card is it? autoexec.bin says it best. Without one: our own note, the symbol files, the unlock script
	hasSym := func(p *cameras.Port) bool {
		st, err := os.Stat(path(root, p.Symbols))
		return err == nil && st.Size() > 0
	}
	s.Port = s.Autoexec.Port
	// In the middle of a change of firmware autoexec.bin is still the old one: our note says where it was going
	if p := cameras.ByID(m.Port); p != nil && (s.Port == nil || m.State == "updating" && p.SameCamera(s.Port)) {
		s.Port = p
	}
	sym := s.Port != nil && hasSym(s.Port)
	for _, p := range cameras.All {
		if s.Port == nil && hasSym(p) {
			s.Port, sym = p, true
		}
	}
	if s.Port == nil {
		s.Port = script
	}
	started := hasMarker && m.State == "updating" || exists(path(root, stageName))
	switch {
	case !s.Autoexec.Whole && mlfiles.OtherCamera(auto):
		s.Kind = Other
	case !s.Autoexec.Whole && (sym || hasMarker || exists(path(root, autoexec))):
		// with the flags on, this is the card that freezes the camera: more urgent than an unfinished copy
		s.Kind = Broken
	case started:
		s.Kind = Unfinished
	case s.Autoexec.Whole && !sym:
		s.Kind = Unfinished
	case s.Autoexec.Whole:
		s.Kind = Ready
	case exists(path(root, "ML/modules")):
		s.Kind = Broken
	}
	return s, nil
}

// photos counts the files in DCIM. After formatting there are only folders.
func photos(dir string) int {
	n, seen := 0, 0
	filepath.WalkDir(dir, func(p string, d fs.DirEntry, err error) error {
		if seen++; seen > 2*MaxPhotos || n == MaxPhotos {
			return fs.SkipAll
		}
		if err == nil && !d.IsDir() && !strings.HasPrefix(d.Name(), ".") {
			n++
		}
		return nil
	})
	return n
}

// Flags tells what we know about EOS_DEVELOP and BOOTDISK without special rights: "on", "off", "likely"
// (Magic Lantern has run from this card) or "unknown". both is what the first sectors say, if they could be read.
func Flags(c disk.Card, s State, both *bool) string {
	switch {
	case both != nil && *both:
		return "on"
	case both != nil:
		return "off"
	case c.HasSerial() && s.FlagsOn == c.Serial && !s.NeedFlags:
		return "on"
	case c.BootLabel == "EOS_DEVELOP":
		return "on"
	case c.BootLabel != "": // FAT32 on Linux: the label is where EOS_DEVELOP would be
		return "off"
	case s.NeedFlags:
		return "unknown"
	case s.RanBefore:
		return "likely"
	}
	return "unknown"
}
