package selfupdate

import (
	"archive/tar"
	"archive/zip"
	"bytes"
	"compress/gzip"
	"errors"
	"fmt"
	"io"
	"os"
	"path"
	"path/filepath"
	"runtime"
	"strings"

	"mlinstaller/project"
)

const maxSize = 128 << 20 // unpacked

var errFormat = errors.New("the file isn't as expected")

func unpack(data []byte, to string) error {
	switch runtime.GOOS {
	case "windows":
		return UnpackWindows(data, to)
	case "darwin":
		return UnpackMac(data, to)
	}
	return UnpackLinux(data, to)
}

// UnpackWindows: the download is the program.
func UnpackWindows(data []byte, to string) error {
	if !bytes.HasPrefix(data, []byte("MZ")) {
		return errFormat
	}
	return writeFile(to, data, 0o755)
}

// UnpackLinux takes the program out of the tar. Only that: names in the tar say nothing about where files go.
func UnpackLinux(data []byte, to string) error {
	gz, err := gzip.NewReader(bytes.NewReader(data))
	if err != nil {
		return errFormat
	}
	for r := tar.NewReader(io.LimitReader(gz, maxSize)); ; {
		h, err := r.Next()
		if err != nil {
			return errFormat // damaged, or the program isn't there
		}
		if strings.TrimPrefix(h.Name, "./") != project.This.Program {
			continue
		}
		if h.Typeflag != tar.TypeReg || h.Size > maxSize {
			return errFormat
		}
		b, err := io.ReadAll(r)
		if err != nil || !bytes.HasPrefix(b, []byte("\x7fELF")) {
			return errFormat
		}
		return writeFile(to, b, 0o755)
	}
}

// UnpackMac takes the app, which is a folder, out of the zip: plain files and folders inside it, nothing else.
func UnpackMac(data []byte, to string) error {
	z, err := zip.NewReader(bytes.NewReader(data), int64(len(data)))
	if err != nil || len(z.File) > 1000 {
		return errFormat
	}
	var total uint64
	found := false
	for _, f := range z.File {
		name, ok := strings.CutPrefix(f.Name, project.This.AppName()+".app/")
		if !ok {
			continue // a folder of its own for Mac's extra data, for example
		}
		dir := strings.HasSuffix(name, "/")
		if name = strings.TrimSuffix(name, "/"); name == "" {
			continue
		}
		total += f.UncompressedSize64
		if !filepath.IsLocal(name) || path.Clean(name) != name || strings.ContainsAny(name, `\:`) || total > maxSize || dir != f.Mode().IsDir() || !dir && !f.Mode().IsRegular() {
			return fmt.Errorf("%w: %q", errFormat, f.Name)
		}
		at := filepath.Join(to, filepath.FromSlash(name))
		if dir {
			if err := os.MkdirAll(at, 0o755); err != nil {
				return err
			}
			continue
		}
		if err := os.MkdirAll(filepath.Dir(at), 0o755); err != nil {
			return err
		}
		r, err := f.Open()
		if err != nil {
			return errFormat
		}
		b, err := io.ReadAll(io.LimitReader(r, maxSize))
		r.Close()
		if err != nil { // the size and the sum of every file are checked here
			return errFormat
		}
		mode := os.FileMode(0o644)
		if f.Mode()&0o100 != 0 {
			mode = 0o755
		}
		if err := writeFile(at, b, mode); err != nil {
			return err
		}
		found = true
	}
	if !found {
		return errFormat
	}
	return nil
}
