// Magic Lantern Webcam: a Canon camera as a webcam over USB, with Magic Lantern's usbcam module. One page in the
// browser shows the way; other programs (OBS) get the picture from an address on this computer.
package main

import (
	"fmt"
	"os"
	"os/signal"
	"syscall"

	"mlwebcam/internal/app"
	"mlwebcam/internal/camera"
)

var version = "dev" // set by the build script

func main() { camera.Main(run) }

func run() {
	browser := true
	for _, arg := range os.Args[1:] {
		switch arg {
		case "--no-browser":
			browser = false
		case "--version":
			fmt.Println(version)
			return
		}
	}
	show := func(ticket, url string) {
		if !browser {
			fmt.Println(url)
		} else if app.OpenBrowser(ticket) != nil {
			app.Alert("Your browser didn't open. Open it yourself and go to this address:\n\n" + ticket)
		}
	}
	if url, alone := app.Alone(); !alone { // opened twice: show the page of the one that is there
		if url == "" {
			app.Alert("The program is running already, but it doesn't answer. Switch the camera off and on, and try again in a moment.")
			return
		}
		show(url, url)
		return
	}
	a, err := app.New(version)
	if err == nil {
		var url string
		var wait func()
		if url, wait, err = a.Serve(); err == nil {
			ends := make(chan os.Signal, 1)
			signal.Notify(ends, os.Interrupt, syscall.SIGTERM)
			go func() { <-ends; a.Quit() }()
			show(a.Ticket(), url)
			wait()
			return
		}
	}
	app.Alert("The program can't start: " + err.Error())
	os.Exit(1)
}
