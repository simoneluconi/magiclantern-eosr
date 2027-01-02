package project

import (
	"strings"
	"testing"
)

func TestProject(t *testing.T) {
	good := string(file)
	if _, err := parse(file); err != nil {
		t.Fatal(err)
	}
	for name, text := range map[string]string{
		"an address instead of owner/name": strings.Replace(good, This.Repo, "https://github.com/a/b", 1),
		"no zip name":                      strings.Replace(good, This.ZipPrefix, "", 1),
		"a folder outside":                 strings.Replace(good, This.DataFolder, "../x", 1),
		"a field that doesn't exist":       strings.Replace(good, `"repo"`, `"repository"`, 1),
	} {
		if _, err := parse([]byte(text)); err == nil {
			t.Errorf("accepted: %s", name)
		}
	}
	for k, v := range This.Links() {
		if k != "zip" && !strings.HasPrefix(v, "https://github.com/"+This.Repo) {
			t.Errorf("%s: %s", k, v)
		}
	}
}
