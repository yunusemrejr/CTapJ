// Command @@{app.slug}: @@{app.tagline|comment}
package main

import "os"

const (
	appName    = "@@{app.name|json}"
	appTagline = "@@{app.tagline|json}"
	appVersion = "@@{app.version|json}"
	appAuthor  = "@@{app.author|json}"
)

func main() {
@@if kind.cli
	os.Exit(cli(os.Args[1:]))
@@elif kind.tui
	os.Exit(tui())
@@elif gui
	os.Exit(gui())
@@else
	os.Exit(serve())
@@end
}
