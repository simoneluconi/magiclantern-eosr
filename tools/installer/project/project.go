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
	Repo            string `json:"repo"`            // "owner/name" on GitHub
	Guide           string `json:"guide"`           // pages of the repository
	Troubleshooting string `json:"troubleshooting"` //
	Program         string `json:"program"`         // start of the names of the published files; with spaces, the name of the Mac app
	AppID           string `json:"app_id"`          // the name of the app for macOS
	DataFolder      string `json:"data_folder"`     // in the user's settings folder: backups of the first sectors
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
	reRepo = regexp.MustCompile(`^[0-9A-Za-z-]+/[0-9A-Za-z._-]+$`)
	reName = regexp.MustCompile(`^[0-9A-Za-z._-]{3,80}$`)
	rePage = regexp.MustCompile(`^[0-9A-Za-z._/-]+$`)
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
	case !rePage.MatchString(p.Troubleshooting):
		return p, bad("troubleshooting")
	case !reName.MatchString(p.Program):
		return p, bad("program")
	case !reName.MatchString(p.AppID):
		return p, bad("app_id")
	case !reName.MatchString(p.DataFolder):
		return p, bad("data_folder")
	}
	return p, nil
}

// Asset is the name of the published file with this program for a system, "" if there is none.
func (p Project) Asset(system string) string {
	if end := map[string]string{"windows": "-Windows.exe", "darwin": "-Mac.zip", "linux": "-Linux.tar.gz"}[system]; end != "" {
		return p.Program + end
	}
	return ""
}

// AppName is the name of the app on a Mac.
func (p Project) AppName() string { return strings.ReplaceAll(p.Program, "-", " ") }

// Page is the address of the repository on GitHub.
func (p Project) Page() string { return "https://github.com/" + p.Repo }

// Links are for the page of the program. "program" downloads the newest one for this system.
func (p Project) Links(system string) map[string]string {
	return map[string]string{
		"program": p.Page() + "/releases/latest/download/" + p.Asset(system),
		"project": p.Page(), "issues": p.Page() + "/issues", "releases": p.Page() + "/releases/latest",
		"guide": p.Page() + "/" + p.Guide, "trouble": p.Page() + "/" + p.Troubleshooting,
	}
}
