// Package cameras has what is special for each camera: one folder for a camera with one firmware, called as the
// platform of Magic Lantern ("R6.190"). To add one, add a folder: see "Another camera, or another firmware" in the
// README.
package cameras

import (
	"bytes"
	"embed"
	"encoding/hex"
	"encoding/json"
	"fmt"
	"io/fs"
	"regexp"
	"slices"
	"sort"
	"strings"

	"mlinstaller/project"
)

// Port is Magic Lantern for one camera with one firmware.
type Port struct {
	ID        string   `json:"-"`          // the folder's name
	Name      string   `json:"name"`       // as written on the camera: "EOS R6"
	Firmware  string   `json:"firmware"`   // as the camera shows it: "1.9.0"
	Repo      string   `json:"repo"`       // where its releases are, if not in the project's repository
	ZipPrefix string   `json:"zip_prefix"` // start of the name of its zip, up to the version
	Symbols   string   `json:"symbols"`    // its symbol file, without which no module is loaded
	Autoexec  Autoexec `json:"autoexec"`
	Unlock    *Unlock  `json:"unlock"` // nil: this camera needs nothing before the first card

	Texts    json.RawMessage   `json:"-"` // what the page says differently for this camera
	Scripts  []Script          `json:"-"` // files of the unlock method
	Versions map[string]string `json:"-"` // first digits of the commit -> release, for the ones published so far
	modules  map[string]bool   // names of modules ever shipped: only these may be removed by an update
}

// Autoexec is how its autoexec.bin is recognised.
type Autoexec struct {
	Camera   string `json:"camera"`   // the lines "Camera   :" and "Firmware :" near the start
	Firmware string `json:"firmware"` //
	Starts   string `json:"starts"`   // first bytes, in hex
	XOR      bool   `json:"xor"`      // the build adds a last word that makes the XOR of the whole file zero
}

// Unlock is how the camera is made to start Magic Lantern from a card, once. There is one method now, "script":
// the files of the folder unlock/ go on a small FAT32 card marked SCRIPT, the camera runs them, and they leave a
// file with the answer. A camera with another way needs a new method, here and in the jobs of the app.
type Unlock struct {
	Method   string `json:"method"`
	Answer   string `json:"answer"`   // the file the camera writes
	Begins   string `json:"begins"`   // its first words
	OK       string `json:"ok"`       // what it says if the camera is unlocked now
	Mismatch string `json:"mismatch"` // and if the firmware is another one
}

// Script is one file of the unlock method.
type Script struct {
	Name string
	Data []byte
}

//go:embed [0-9A-Z]*.[0-9]*
var files embed.FS

// All are the cameras this program knows.
var All = func() []*Port {
	list, err := Load(files)
	if err != nil {
		panic(err)
	}
	return list
}()

// ByID returns a port, or nil.
func ByID(id string) *Port {
	for _, p := range All {
		if p.ID == id {
			return p
		}
	}
	return nil
}

// GitHub is the repository with the releases.
func (p *Port) GitHub() string {
	if p.Repo != "" {
		return p.Repo
	}
	return project.This.Repo
}

// SameCamera: maybe with another firmware.
func (p *Port) SameCamera(o *Port) bool { return p != nil && o != nil && p.Name == o.Name }

// Ours: is this file name in ML/modules one that this port has shipped at some time?
func (p *Port) Ours(name string) bool {
	low := strings.ToLower(name)
	base, ext, _ := strings.Cut(low, ".")
	return (ext == "mo" || ext == "hid") && p.modules[base] || "ml/modules/"+low == strings.ToLower(p.Symbols)
}

// StartBytes of its autoexec.bin.
func (p *Port) StartBytes() []byte { b, _ := hex.DecodeString(p.Autoexec.Starts); return b }

var (
	reID       = regexp.MustCompile(`^[0-9A-Z][0-9A-Za-z]{0,19}\.[0-9]{2,4}$`)
	reName     = regexp.MustCompile(`^[0-9A-Za-z .-]{2,40}$`)
	reFirmware = regexp.MustCompile(`^[0-9]+\.[0-9]+\.[0-9]+[0-9A-Za-z]*$`)
	reRepo     = regexp.MustCompile(`^([0-9A-Za-z-]+/[0-9A-Za-z._-]+)?$`)
	rePrefix   = regexp.MustCompile(`^[0-9A-Za-z._-]{3,80}$`)
	reSymbols  = regexp.MustCompile(`^ML/modules/[0-9A-Za-z_]+\.sym$`)
	reWord     = regexp.MustCompile(`^[0-9A-Za-z]+$`)
	reFile     = regexp.MustCompile(`^[0-9A-Za-z_]{1,8}\.[0-9A-Za-z]{1,3}$`)
	reCommit   = regexp.MustCompile(`^[0-9a-f]{7,40}$`)
	reHex      = regexp.MustCompile(`^([0-9a-f]{2}){0,16}$`)
)

// Load reads and checks the folders of f.
func Load(f fs.FS) ([]*Port, error) {
	dirs, err := fs.ReadDir(f, ".")
	if err != nil {
		return nil, err
	}
	var list []*Port
	for _, d := range dirs {
		if !d.IsDir() {
			continue
		}
		if !reID.MatchString(d.Name()) {
			return nil, fmt.Errorf("cameras/%s: the name must be like R6.190", d.Name())
		}
		p, err := load(f, d.Name())
		if err != nil {
			return nil, fmt.Errorf("cameras/%s: %w", d.Name(), err)
		}
		for _, o := range list {
			if o.Name == p.Name && o.Firmware == p.Firmware || o.Symbols == p.Symbols || o.ZipPrefix == p.ZipPrefix && o.GitHub() == p.GitHub() ||
				o.Autoexec.Camera == p.Autoexec.Camera && o.Autoexec.Firmware == p.Autoexec.Firmware {
				return nil, fmt.Errorf("cameras/%s: can't be told from %s", p.ID, o.ID)
			}
		}
		list = append(list, p)
	}
	if len(list) == 0 {
		return nil, fmt.Errorf("no cameras")
	}
	return list, nil
}

func strict(b []byte, v any) error {
	d := json.NewDecoder(bytes.NewReader(b))
	d.DisallowUnknownFields()
	return d.Decode(v)
}

func load(f fs.FS, id string) (*Port, error) {
	p := &Port{ID: id, modules: map[string]bool{}}
	b, err := fs.ReadFile(f, id+"/camera.json")
	if err != nil {
		return nil, err
	}
	if err := strict(b, p); err != nil {
		return nil, fmt.Errorf("camera.json: %w", err)
	}
	for _, c := range []struct {
		field string
		ok    bool
	}{
		{"name", reName.MatchString(p.Name)}, {"firmware", reFirmware.MatchString(p.Firmware)}, {"repo", reRepo.MatchString(p.Repo)},
		{"zip_prefix", rePrefix.MatchString(p.ZipPrefix)}, {"symbols", reSymbols.MatchString(p.Symbols)},
		{"autoexec.camera", reWord.MatchString(p.Autoexec.Camera)}, {"autoexec.firmware", reWord.MatchString(p.Autoexec.Firmware)},
		{"autoexec.starts", reHex.MatchString(p.Autoexec.Starts)},
	} {
		if !c.ok {
			return nil, fmt.Errorf("camera.json: check %s", c.field)
		}
	}
	if p.Texts, err = fs.ReadFile(f, id+"/texts.en.json"); err != nil {
		return nil, err
	}
	var texts map[string]any
	if err := json.Unmarshal(p.Texts, &texts); err != nil {
		return nil, fmt.Errorf("texts.en.json: %w", err)
	}
	if b, err = fs.ReadFile(f, id+"/versions.json"); err != nil {
		return nil, err
	}
	if err := json.Unmarshal(b, &p.Versions); err != nil {
		return nil, fmt.Errorf("versions.json: %w", err)
	}
	for c, v := range p.Versions {
		if !reCommit.MatchString(c) || v == "" {
			return nil, fmt.Errorf("versions.json: check %q", c)
		}
	}
	if b, err = fs.ReadFile(f, id+"/modules.txt"); err != nil {
		return nil, err
	}
	for _, m := range strings.Fields(string(b)) {
		p.modules[strings.ToLower(m)] = true
	}
	if p.Unlock == nil {
		return p, nil
	}
	u := p.Unlock
	if u.Method != "script" {
		return nil, fmt.Errorf("camera.json: unknown unlock method %q", u.Method)
	}
	if !reFile.MatchString(u.Answer) || u.Begins == "" || u.OK == "" || u.Mismatch == "" {
		return nil, fmt.Errorf("camera.json: check unlock")
	}
	scripts, err := fs.ReadDir(f, id+"/unlock")
	if err != nil {
		return nil, err
	}
	for _, s := range scripts {
		if !reFile.MatchString(s.Name()) {
			return nil, fmt.Errorf("unlock/%s: the camera reads only short names", s.Name())
		}
		b, err := fs.ReadFile(f, id+"/unlock/"+s.Name())
		if err != nil {
			return nil, err
		}
		p.Scripts = append(p.Scripts, Script{s.Name(), b})
	}
	// script.req last: it's the file that makes the camera look for the others
	sort.SliceStable(p.Scripts, func(i, j int) bool {
		return !strings.EqualFold(p.Scripts[i].Name, "script.req") && strings.EqualFold(p.Scripts[j].Name, "script.req")
	})
	if !slices.ContainsFunc(p.Scripts, func(s Script) bool { return strings.EqualFold(s.Name, "script.req") }) {
		return nil, fmt.Errorf("unlock/script.req is missing")
	}
	return p, nil
}
