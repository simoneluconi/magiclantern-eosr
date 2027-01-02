package project

import "testing"

func TestProject(t *testing.T) {
	if This.AppName() != "Magic Lantern Webcam" {
		t.Error(This.AppName()) // the page's texts and the tests know it by this name
	}
	good := `{"repo":"a/b","guide":"g","install":"https://a.example/x","program":"My-Cam","app_id":"a.b"}`
	if _, err := parse([]byte(good)); err != nil {
		t.Error(err)
	}
	for _, s := range []string{`{}`, `{"repo":"a b"}`, `{"repo":"a/b","guide":"g","install":"javascript:x","program":"My-Cam","app_id":"a.b"}`, `{"other":1}`} {
		if _, err := parse([]byte(s)); err == nil {
			t.Error("taken:", s)
		}
	}
}
