// Package cameras has what the page shows differently for each camera: one folder for a camera with one firmware,
// called as the platform of Magic Lantern ("R6.190"). What the camera can do isn't here: its module says it. To add
// one, add a folder: see "Another camera" in the README.
package cameras

import (
	"bytes"
	"embed"
	"encoding/json"
	"encoding/xml"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"path"
	"regexp"
	"slices"
	"strconv"
)

// Camera is one folder.
type Camera struct {
	Port     string `json:"-"`        // the folder's name
	Name     string `json:"name"`     // as written on the camera: "EOS R6"
	Model    string `json:"model"`    // as the camera says it over USB: "Canon EOS R6"
	Firmware string `json:"firmware"` // as the camera shows it: "1.9.0"
	USB      string `json:"usb"`      // its USB product number: taken first when several cameras are connected
}

// Files of a folder that the page asks for.
var Files = []string{"texts.en.json", "camera.svg", "dial.svg"}

//go:embed [0-9A-Z]*.[0-9]*
var files embed.FS

// All are the cameras this program knows.
var All = func() []Camera {
	list, err := Load(files)
	if err != nil {
		panic(err)
	}
	return list
}()

// ByPort returns a camera, or nil.
func ByPort(port string) *Camera {
	if i := slices.IndexFunc(All, func(c Camera) bool { return c.Port == port }); i >= 0 {
		return &All[i]
	}
	return nil
}

// ByModel finds the camera by what it says over USB, or nil. Its firmware isn't known then.
func ByModel(model string) *Camera {
	if i := slices.IndexFunc(All, func(c Camera) bool { return c.Model == model }); i >= 0 {
		return &All[i]
	}
	return nil
}

// Products are the USB product numbers.
func Products() (list []int) {
	for _, c := range All {
		n, _ := strconv.ParseInt(c.USB, 16, 32)
		list = append(list, int(n))
	}
	return list
}

// File returns a file of a camera for the page, or nil.
func File(port, name string) []byte {
	if ByPort(port) == nil || !slices.Contains(Files, name) {
		return nil
	}
	b, _ := files.ReadFile(port + "/" + name)
	return b
}

var (
	rePort     = regexp.MustCompile(`^[0-9A-Z][0-9A-Za-z]{0,19}\.[0-9]{2,4}$`)
	reName     = regexp.MustCompile(`^[0-9A-Za-z .-]{2,40}$`)
	reFirmware = regexp.MustCompile(`^[0-9]+\.[0-9]+\.[0-9]+[0-9A-Za-z]*$`)
	reUSB      = regexp.MustCompile(`^[0-9a-f]{4}$`)
)

// Load reads and checks the folders of f.
func Load(f fs.FS) ([]Camera, error) {
	dirs, err := fs.ReadDir(f, ".")
	if err != nil {
		return nil, err
	}
	var list []Camera
	for _, d := range dirs {
		if !d.IsDir() {
			continue
		}
		c, err := load(f, d.Name())
		if err != nil {
			return nil, fmt.Errorf("cameras/%s: %w", d.Name(), err)
		}
		list = append(list, c)
	}
	if len(list) == 0 {
		return nil, errors.New("no cameras")
	}
	return list, nil
}

func load(f fs.FS, port string) (Camera, error) {
	c := Camera{Port: port}
	b, err := fs.ReadFile(f, path.Join(port, "camera.json"))
	if err != nil {
		return c, err
	}
	d := json.NewDecoder(bytes.NewReader(b))
	d.DisallowUnknownFields()
	if err := d.Decode(&c); err != nil {
		return c, fmt.Errorf("camera.json: %w", err)
	}
	for field, ok := range map[string]bool{"the folder's name": rePort.MatchString(port), "name": reName.MatchString(c.Name),
		"model": reName.MatchString(c.Model), "firmware": reFirmware.MatchString(c.Firmware), "usb": reUSB.MatchString(c.USB)} {
		if !ok {
			return c, fmt.Errorf("check %s", field)
		}
	}
	for _, name := range Files {
		b, err := fs.ReadFile(f, path.Join(port, name))
		if err != nil {
			return c, err
		}
		if path.Ext(name) == ".json" {
			err = json.Unmarshal(b, &map[string]any{})
		} else {
			err = drawing(b)
		}
		if err != nil {
			return c, fmt.Errorf("%s: %w", name, err)
		}
	}
	return c, nil
}

// drawing: plain shapes and texts only, the page puts them in as they are
func drawing(b []byte) error {
	d := xml.NewDecoder(bytes.NewReader(b))
	for {
		t, err := d.Token()
		if err == io.EOF {
			return nil
		} else if err != nil {
			return err
		}
		e, ok := t.(xml.StartElement)
		if !ok {
			continue
		}
		if !slices.Contains([]string{"svg", "g", "path", "rect", "circle", "ellipse", "text"}, e.Name.Local) {
			return fmt.Errorf("<%s> isn't allowed", e.Name.Local)
		}
		for _, a := range e.Attr {
			if len(a.Name.Local) > 1 && a.Name.Local[:2] == "on" || a.Name.Local == "style" || a.Name.Local == "href" {
				return fmt.Errorf("%s isn't allowed", a.Name.Local)
			}
		}
	}
}
