// Magic Lantern card installer: prepares SD cards for Magic Lantern, one step at a time. The cameras are in cameras/.
package main

import (
	"fmt"
	"os"

	"mlinstaller/internal/app"
	"mlinstaller/internal/helper"
)

var version = "dev" // set by the build script

func main() {
	if len(os.Args) > 1 && os.Args[1] == "--card-helper" {
		os.Exit(helper.Main(os.Args[2:]))
	}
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
	if url := app.Running(); url != "" { // opened twice: show the page of the one that is there
		show(url, url)
		return
	}
	a, err := app.New(version)
	if err != nil {
		app.Alert("The program can't start: " + err.Error())
		os.Exit(1)
	}
	url, wait, err := a.Serve()
	if err != nil {
		app.Alert("The program can't start: " + err.Error())
		os.Exit(1)
	}
	show(a.Ticket(), url)
	wait()
}
