package cameras

import (
	"encoding/json"
	"os"
	"strings"
	"testing"
	"testing/fstest"
)

func TestAll(t *testing.T) {
	c := ByPort("R6.190")
	if c == nil || ByModel("Canon EOS R6") != c || ByModel("Canon EOS R6m2") != nil || Products()[0] != 0x32f5 {
		t.Fatal(c)
	}
	if File("R6.190", "camera.svg") == nil || File("R6.190", "camera.json") != nil || File("../R6.190", "camera.svg") != nil || File("R6.190", "../R6.190/camera.svg") != nil {
		t.Error("the wrong files")
	}
}

// The texts of a camera take the place of those of the page: each must have one there, with the same kind.
func TestTexts(t *testing.T) {
	b, err := os.ReadFile("../internal/app/web/texts.en.json")
	if err != nil {
		t.Fatal(err)
	}
	var page map[string]any
	if err := json.Unmarshal(b, &page); err != nil {
		t.Fatal(err)
	}
	for _, c := range All {
		var own map[string]any
		json.Unmarshal(File(c.Port, "texts.en.json"), &own)
		for k, v := range own {
			p, there := page[k].(map[string]any)
			if !there {
				t.Errorf("%s: the page has no %q", c.Port, k)
				continue
			}
			if k == "setting" { // a page for each word of its module
				continue
			}
			for k2 := range v.(map[string]any) {
				if _, there := p[k2]; !there && k2 != "steps" && k2 != "picture" {
					t.Errorf("%s: the page has no %s.%s", c.Port, k, k2)
				}
			}
		}
	}
}

func TestLoad(t *testing.T) {
	good := func() fstest.MapFS {
		f := fstest.MapFS{}
		for name, s := range map[string]string{"camera.json": `{"name":"EOS X1","model":"Canon EOS X1","firmware":"1.0.0","usb":"1234"}`,
			"texts.en.json": "{}", "camera.svg": `<svg><g class="part"/></svg>`, "dial.svg": "<svg/>"} {
			f["X1.100/"+name] = &fstest.MapFile{Data: []byte(s)}
		}
		return f
	}
	if l, err := Load(good()); err != nil || l[0].Port != "X1.100" {
		t.Fatal(l, err)
	}
	for name, s := range map[string]string{"camera.json": `{"name":"EOS X1"}`, "texts.en.json": "[", "camera.svg": "<svg><script/></svg>", "dial.svg": `<svg onload="x"/>`} {
		f := good()
		f["X1.100/"+name] = &fstest.MapFile{Data: []byte(s)}
		if _, err := Load(f); err == nil || !strings.Contains(err.Error(), "X1.100") {
			t.Error(name, err)
		}
	}
	f := good()
	delete(f, "X1.100/dial.svg")
	if _, err := Load(f); err == nil {
		t.Error("a file is missing")
	}
}
