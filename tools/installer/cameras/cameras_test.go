package cameras

import (
	"io/fs"
	"os"
	"strings"
	"testing"
	"testing/fstest"
)

// Every folder here is in the program: one with a name that isn't right would be left out without a word.
func TestFolders(t *testing.T) {
	dirs, err := os.ReadDir(".")
	if err != nil {
		t.Fatal(err)
	}
	for _, d := range dirs {
		if d.IsDir() && d.Name() != "testports" && ByID(d.Name()) == nil {
			t.Errorf("cameras/%s isn't in the program: its name must be like R6.190", d.Name())
		}
	}
	if _, err := Load(os.DirFS("testports")); err != nil {
		t.Error(err)
	}
}

func TestLoadIsStrict(t *testing.T) {
	good := func() fstest.MapFS {
		m := fstest.MapFS{}
		sub, _ := fs.Sub(files, "R6.190")
		fs.WalkDir(sub, ".", func(p string, d fs.DirEntry, err error) error {
			if !d.IsDir() {
				b, _ := fs.ReadFile(sub, p)
				m["R6.190/"+p] = &fstest.MapFile{Data: b}
			}
			return nil
		})
		return m
	}
	if _, err := Load(good()); err != nil {
		t.Fatal(err)
	}
	change := func(file, from, to string) func(fstest.MapFS) {
		return func(m fstest.MapFS) {
			b := string(m["R6.190/"+file].Data)
			if !strings.Contains(b, from) {
				t.Fatalf("%s: no %q", file, from)
			}
			m["R6.190/"+file] = &fstest.MapFile{Data: []byte(strings.Replace(b, from, to, 1))}
		}
	}
	for name, f := range map[string]func(fstest.MapFS){
		"a field that doesn't exist": change("camera.json", `"symbols"`, `"symbol"`),
		"symbols outside ML/modules": change("camera.json", "ML/modules/R6_190.sym", "ML/../R6_190.sym"),
		"an unknown method":          change("camera.json", `"script"`, `"firmware"`),
		"an empty commit":            change("versions.json", `"b09748e62"`, `""`),
		"texts that aren't JSON":     change("texts.en.json", "{", ""),
		"no script.req":              func(m fstest.MapFS) { delete(m, "R6.190/unlock/script.req") },
		"a name with two dots":       func(m fstest.MapFS) { m["5D3.1.1.3/camera.json"] = &fstest.MapFile{Data: []byte("{}")} },
		"the same camera twice": func(m fstest.MapFS) {
			for n, f := range good() {
				m[strings.Replace(n, "R6.190", "R6.191", 1)] = f
			}
		},
	} {
		m := good()
		f(m)
		if _, err := Load(m); err == nil {
			t.Errorf("accepted: %s", name)
		}
	}
}
