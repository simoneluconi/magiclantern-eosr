package cardfiles

import (
	"bytes"
	"os"
	"strings"

	"mlinstaller/cameras"
	"mlinstaller/internal/disk"
)

// WriteScript puts the unlock script of a camera on a card and removes the answer of an earlier run, which would
// look like a fresh one.
func WriteScript(root string, port *cameras.Port, still func() error) error {
	if err := still(); err != nil {
		return err
	}
	if err := remove(path(root, port.Unlock.Answer)); err != nil {
		return err
	}
	for _, f := range port.Scripts {
		if b, err := disk.ReadFile(path(root, f.Name)); err == nil && bytes.Equal(b, f.Data) {
			continue
		}
		if err := still(); err != nil {
			return err
		}
		if err := writeSwap(path(root, f.Name), f.Data); err != nil {
			return err
		}
	}
	if err := disk.SyncVolume(root); err != nil {
		return err
	}
	if !ScriptOK(root, port) {
		return ErrCheck
	}
	return nil
}

// ScriptOK: all the files of this camera's unlock script are on the card, whole.
func ScriptOK(root string, port *cameras.Port) bool {
	for _, f := range port.Scripts {
		if b, err := disk.ReadFile(path(root, f.Name)); err != nil || !bytes.Equal(b, f.Data) {
			return false
		}
	}
	return len(port.Scripts) > 0
}

// scriptOn says whose unlock script is on the card, or nil.
func scriptOn(root string) *cameras.Port {
	for _, p := range cameras.All {
		if ScriptOK(root, p) {
			return p
		}
	}
	return nil
}

// unlockFile: is this name one of an unlock script, or of its answer? For those the card doesn't count as used.
func unlockFile(name string) bool {
	for _, p := range cameras.All {
		for _, f := range p.Scripts {
			if strings.EqualFold(f.Name, name) {
				return true
			}
		}
		if p.Unlock != nil && strings.EqualFold(p.Unlock.Answer, name) {
			return true
		}
	}
	return false
}

// RemoveScript takes the unlock scripts off a card that will be used for Magic Lantern. Files with the same names
// but another content are not ours and stay.
func RemoveScript(root string, still func() error) error {
	gone := func(name string) error {
		if err := still(); err != nil {
			return err
		}
		return remove(path(root, name))
	}
	for _, p := range cameras.All {
		for _, f := range p.Scripts {
			if b, err := os.ReadFile(path(root, f.Name)); err == nil && bytes.Equal(b, f.Data) {
				if err := gone(f.Name); err != nil {
					return err
				}
			}
		}
		if p.Unlock != nil && readAnswer(root, p) != "" {
			if err := gone(p.Unlock.Answer); err != nil {
				return err
			}
		}
	}
	return nil
}

// readAnswer reads what the script wrote on the camera: "", "ok", "mismatch" or "partial".
func readAnswer(root string, p *cameras.Port) string {
	u := p.Unlock
	b, err := os.ReadFile(path(root, u.Answer))
	switch text := string(b); {
	case err != nil:
		return ""
	case strings.Contains(text, u.OK):
		return "ok"
	case strings.Contains(text, u.Mismatch):
		return "mismatch"
	case strings.HasPrefix(u.Begins, text) || strings.HasPrefix(text, u.Begins): // also empty or cut
		return "partial"
	}
	return ""
}
