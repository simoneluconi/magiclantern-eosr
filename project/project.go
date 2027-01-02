// Package project says where this program belongs: the repository with the releases, and its links. For a fork only
// project.json has to change (see "Your own fork" in the README). What is special for each camera is in cameras/.
package project

import (
	"bytes"
	_ "embed"
	"encoding/json"
	"regexp"
	"strings"
)

// Project is project.json. It is built into the program: nothing is read from outside.
type Project struct {
	Repo    string `json:"repo"`    // "owner/name" on GitHub
	Guide   string `json:"guide"`   // a page of the repository
	Install string `json:"install"` // where people get Magic Lantern for their card
	Program string `json:"program"` // start of the names of the published files; with spaces, the name of the Mac app
	AppID   string `json:"app_id"`  // the name of the app for macOS
}

//go:embed project.json
var file []byte

// This is the project this program was built for.
var This = func() Project {
	p, err := parse(file)
	if err != nil {
		panic("project.json: " + err.Error())
	}
	return p
}()

var (
	reRepo    = regexp.MustCompile(`^[0-9A-Za-z-]+/[0-9A-Za-z._-]+$`)
	reName    = regexp.MustCompile(`^[0-9A-Za-z._-]{3,80}$`)
	rePage    = regexp.MustCompile(`^[0-9A-Za-z._/-]+$`)
	reInstall = regexp.MustCompile(`^https://[0-9A-Za-z._/#-]+$`)
)

type bad string

func (b bad) Error() string { return "check " + string(b) }

func parse(b []byte) (Project, error) {
	var p Project
	d := json.NewDecoder(bytes.NewReader(b))
	d.DisallowUnknownFields()
	if err := d.Decode(&p); err != nil {
		return p, err
	}
	switch {
	case !reRepo.MatchString(p.Repo):
		return p, bad("repo")
	case !rePage.MatchString(p.Guide):
		return p, bad("guide")
	case !reInstall.MatchString(p.Install):
		return p, bad("install")
	case !reName.MatchString(p.Program):
		return p, bad("program")
	case !reName.MatchString(p.AppID):
		return p, bad("app_id")
	}
	return p, nil
}

// AppName is the program's name as people read it.
func (p Project) AppName() string { return strings.ReplaceAll(p.Program, "-", " ") }

// Links are for the page of the program.
func (p Project) Links() map[string]string {
	page := "https://github.com/" + p.Repo
	return map[string]string{"install": p.Install, "guide": page + "/" + p.Guide, "ask": page + "/issues"}
}
