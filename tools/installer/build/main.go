// Command build makes the files to publish, for all systems, from any system with Go:
//
//	go run ./build 1.2.3
//
// The version must be the one of the release, without "v": with it the program knows when there is a newer one.
// Without a version it's a build to try, which never updates itself.
//
// dist/ gets one file for Windows, one for the Mac (Intel and Apple silicon together) and one for Linux.
package main

import (
	"archive/tar"
	"archive/zip"
	"bytes"
	"compress/gzip"
	"crypto/sha256"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"time"

	"mlinstaller/project"
)

const syso = "rsrc_windows_amd64.syso"

var (
	appName = project.This.AppName()
	file    = project.This.Program
	bundle  = project.This.AppID
)

// the date inside the archives: fixed, so that the same source gives the same files
var stamp = time.Date(2027, 1, 1, 12, 0, 0, 0, time.UTC)

func check(err error) {
	if err != nil {
		fmt.Fprintln(os.Stderr, "build:", err)
		os.Exit(1)
	}
}

func compile(system, arch, version, out string) []byte {
	flags := "-s -w -buildid= -X main.version=" + version
	if system == "windows" {
		flags += " -H windowsgui"
	}
	cmd := exec.Command("go", "build", "-trimpath", "-buildvcs=false", "-ldflags", flags, "-o", out, ".")
	cmd.Env = append(os.Environ(), "GOOS="+system, "GOARCH="+arch, "CGO_ENABLED=0")
	cmd.Stdout, cmd.Stderr = os.Stdout, os.Stderr
	check(cmd.Run())
	b, err := os.ReadFile(out)
	check(err)
	return b
}

func main() {
	version := "dev"
	if len(os.Args) > 1 {
		version = strings.TrimPrefix(os.Args[1], "v")
	}
	if _, err := os.Stat("go.mod"); err != nil {
		check(fmt.Errorf("run it from the folder with go.mod"))
	}
	check(os.MkdirAll("dist", 0o755))
	tmp, err := os.MkdirTemp("", "build")
	check(err)
	defer os.RemoveAll(tmp)

	// Windows: icon, name and manifest go in as a resource that the Go linker picks up
	check(os.WriteFile(syso, windowsResource(version), 0o644))
	exe := compile("windows", "amd64", version, filepath.Join(tmp, "w.exe"))
	check(os.Remove(syso))
	write(project.This.Asset("windows"), exe)

	// Linux: a tar keeps the mark that makes the file a program
	write(project.This.Asset("linux"), linuxTar(compile("linux", "amd64", version, filepath.Join(tmp, "l"))))

	// Mac
	intel, arm := compile("darwin", "amd64", version, filepath.Join(tmp, "a")), compile("darwin", "arm64", version, filepath.Join(tmp, "b"))
	files, err := macApp(intel, arm, version)
	check(err)
	write(project.This.Asset("darwin"), macZip(files))

	var sums strings.Builder
	for _, system := range []string{"windows", "darwin", "linux"} {
		n := project.This.Asset(system)
		b, err := os.ReadFile("dist/" + n)
		check(err)
		fmt.Fprintf(&sums, "%x  %s\n", sha256.Sum256(b), n)
	}
	check(os.WriteFile("dist/SHA256SUMS.txt", []byte(sums.String()), 0o644))
}

func linuxTar(program []byte) []byte {
	var out bytes.Buffer
	gz, _ := gzip.NewWriterLevel(&out, gzip.BestCompression)
	tw := tar.NewWriter(gz)
	check(tw.WriteHeader(&tar.Header{Name: file, Mode: 0o755, Size: int64(len(program)), ModTime: stamp}))
	tw.Write(program)
	check(tw.Close())
	check(gz.Close())
	return out.Bytes()
}

func macZip(files []appFile) []byte {
	var out bytes.Buffer
	zw := zip.NewWriter(&out)
	for _, f := range files {
		h := &zip.FileHeader{Name: appName + ".app/" + f.name, Method: zip.Deflate, Modified: stamp}
		h.SetMode(f.mode)
		w, err := zw.CreateHeader(h)
		check(err)
		_, err = io.Copy(w, bytes.NewReader(f.data))
		check(err)
	}
	check(zw.Close())
	return out.Bytes()
}

func write(name string, b []byte) {
	check(os.WriteFile("dist/"+name, b, 0o755))
	fmt.Printf("dist/%s  %.1f MB\n", name, float64(len(b))/1e6)
}
