// Package project says where this program belongs: the repository with the releases, and its links. For a fork only
// project.json has to change (see "Your own fork" in the README).
package project

import (
	"bytes"
	_ "embed"
	"encoding/json"
	"regexp"
)

// Project is project.json. It is built into the program: nothing is read from outside.
type Project struct {
	Repo            string `json:"repo"`            // "owner/name" on GitHub
	ZipPrefix       string `json:"zip_prefix"`      // start of the name of the release zip, up to the version
	Guide           string `json:"guide"`           // pages of the repository
	Troubleshooting string `json:"troubleshooting"` //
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
	case !reName.MatchString(p.ZipPrefix):
		return p, bad("zip_prefix")
	case !rePage.MatchString(p.Guide):
		return p, bad("guide")
	case !rePage.MatchString(p.Troubleshooting):
		return p, bad("troubleshooting")
	case !reName.MatchString(p.AppID):
		return p, bad("app_id")
	case !reName.MatchString(p.DataFolder):
		return p, bad("data_folder")
	}
	return p, nil
}

// Page is the address of the repository on GitHub.
func (p Project) Page() string { return "https://github.com/" + p.Repo }

// Links are for the page of the program.
func (p Project) Links() map[string]string {
	return map[string]string{
		"project": p.Page(), "issues": p.Page() + "/issues", "releases": p.Page() + "/releases/latest",
		"guide": p.Page() + "/" + p.Guide, "trouble": p.Page() + "/" + p.Troubleshooting, "zip": p.ZipPrefix,
	}
}
