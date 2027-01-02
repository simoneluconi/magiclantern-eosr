package cardfiles

import (
	"bytes"
	_ "embed"
	"os"
	"strings"

	"mlinstaller/internal/disk"
)

// The script that unlocks the camera: copies of tools/r6/bootflag-enable/ in the repository.
var (
	//go:embed unlock/script.req
	scriptReq []byte
	//go:embed unlock/extend.m
	extendM []byte
)

const bootflagName = "BOOTFLAG.TXT"

var scriptFiles = []struct {
	name string
	data *[]byte
}{{"script.req", &scriptReq}, {"extend.m", &extendM}}

// WriteScript puts the unlock script on a card and removes the answer of an earlier run, which would look like a
// fresh one.
func WriteScript(root string, still func() error) error {
	if err := still(); err != nil {
		return err
	}
	if err := remove(path(root, bootflagName)); err != nil {
		return err
	}
	for _, f := range scriptFiles {
		if b, err := disk.ReadFile(path(root, f.name)); err == nil && bytes.Equal(b, *f.data) {
			continue
		}
		if err := still(); err != nil {
			return err
		}
		if err := writeSwap(path(root, f.name), *f.data); err != nil {
			return err
		}
	}
	if err := disk.SyncVolume(root); err != nil {
		return err
	}
	if !scriptOK(root) {
		return ErrCheck
	}
	return nil
}

func scriptOK(root string) bool {
	for _, f := range scriptFiles {
		if b, err := disk.ReadFile(path(root, f.name)); err != nil || !bytes.Equal(b, *f.data) {
			return false
		}
	}
	return true
}

// ScriptOK: both files of the unlock script are on the card, whole.
func ScriptOK(root string) bool { return scriptOK(root) }

// RemoveScript takes the unlock script off a card that will be used for Magic Lantern. Files with the same names
// but another content are not ours and stay.
func RemoveScript(root string, still func() error) error {
	gone := func(name string) error {
		if err := still(); err != nil {
			return err
		}
		return remove(path(root, name))
	}
	for _, f := range scriptFiles {
		if b, err := os.ReadFile(path(root, f.name)); err == nil && bytes.Equal(b, *f.data) {
			if err := gone(f.name); err != nil {
				return err
			}
		}
	}
	if readBootflag(root) != "" {
		return gone(bootflagName)
	}
	return nil
}

// readBootflag reads what the script wrote on the camera.
func readBootflag(root string) string {
	b, err := os.ReadFile(path(root, bootflagName))
	switch text := string(b); {
	case err != nil:
		return ""
	case strings.Contains(text, "EnableBootDisk() called"):
		return "ok"
	case strings.Contains(text, "signature mismatch"):
		return "mismatch"
	case strings.HasPrefix("fw signature", text) || strings.HasPrefix(text, "fw signature"): // also empty or cut
		return "partial"
	}
	return ""
}
