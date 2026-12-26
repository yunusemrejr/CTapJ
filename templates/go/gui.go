package main

import (
	"image/color"
	"io"
	"os"
	"path/filepath"

	"fyne.io/fyne/v2"
	"fyne.io/fyne/v2/app"
	"fyne.io/fyne/v2/canvas"
	"fyne.io/fyne/v2/container"
	"fyne.io/fyne/v2/dialog"
	"fyne.io/fyne/v2/theme"
	"fyne.io/fyne/v2/widget"
)

// Desktop window built with Fyne. Every control sits at the position chosen in the
// designer; controls that stretch keep their distance to the right or bottom edge.

const winW, winH, sideW = @@{win.w}, @@{win.h}, @@{win.side}

type control struct {
	kind, name, text, value, action, arg string
	x, y, w, h                           float32
	growW, growH                         bool
	options                              []string
}

type page struct {
	id, title string
	controls  []control
}

var pages = []page{
@@for p in pages
	{"@@{p.slug}", "@@{p.title|json}", []control{
@@for b in p.blocks
		{kind: "@@{b.type}", name: "@@{b.name}", text: "@@{b.title|json}", value: "@@{b.init|json}", action: "@@{b.action}", arg: "@@{b.arg}", x: @@{b.x}, y: @@{b.y}, w: @@{b.w}, h: @@{b.h}, growW: @@{?b.gw:true}@@{?!b.gw:false}, growH: @@{?b.gh:true}@@{?!b.gh:false}, options: []string{@@{b.option_list}}},
@@end
	}},
@@end
}

type brand struct{ fyne.Theme }

func rgb(v uint32) color.Color {
	return color.NRGBA{uint8(v >> 16), uint8(v >> 8), uint8(v), 255}
}

func (b brand) Color(n fyne.ThemeColorName, v fyne.ThemeVariant) color.Color {
	switch n {
	case theme.ColorNamePrimary:
		return rgb(0x@@{brand.primary_hex})
	case theme.ColorNameForegroundOnPrimary:
		return rgb(0x@@{brand.on_primary_hex})
	case theme.ColorNameBackground:
		return rgb(0x@@{brand.bg_hex})
	case theme.ColorNameForeground:
		return rgb(0x@@{brand.fg_hex})
	case theme.ColorNameInputBackground, theme.ColorNameButton, theme.ColorNameMenuBackground, theme.ColorNameOverlayBackground:
		return rgb(0x@@{brand.surface_hex})
	case theme.ColorNameInputBorder, theme.ColorNameSeparator:
		return rgb(0x@@{brand.line_hex})
	case theme.ColorNamePlaceHolder:
		return rgb(0x@@{brand.muted_hex})
	}
	return b.Theme.Color(n, v)
}

// placed is the layout: it moves every object to its designed position.
type placed []control

func (p placed) MinSize([]fyne.CanvasObject) fyne.Size { return fyne.NewSize(320, 240) }

func (p placed) Layout(objects []fyne.CanvasObject, size fyne.Size) {
	for i, o := range objects {
		c := p[i]
		w, h := c.w, c.h
		if c.growW {
			w = max(40, size.Width-(winW-sideW-c.w))
		}
		if c.growH {
			h = max(40, size.Height-(winH-c.h))
		}
		o.Move(fyne.NewPos(c.x, c.y))
		o.Resize(fyne.NewSize(w, h))
	}
}

// input reads and writes one field, whatever widget it is.
type input struct {
	get func() string
	set func(string)
}

func gui() int {
	a := app.NewWithID("@@{app.id|json}")
	a.Settings().SetTheme(brand{theme.DefaultTheme()})
	win := a.NewWindow(appName)
	icon := "icon.png"
	if _, err := os.Stat(icon); err != nil {
		exe, _ := os.Executable()
		icon = filepath.Join(filepath.Dir(filepath.Dir(exe)), "icon.png")
	}
	if res, err := fyne.LoadResourceFromPath(icon); err == nil {
		win.SetIcon(res)
	}
	body := container.NewStack()
	show := func(id string) {
		for i, p := range pages {
			if p.id == id {
				for k, o := range body.Objects {
					if k == i {
						o.Show()
					} else {
						o.Hide()
					}
				}
			}
		}
	}
	for _, p := range pages {
		body.Add(build(win, p, icon, show))
	}
	show(pages[0].id)
	var content fyne.CanvasObject = body
	if len(pages) > 1 {
		list := widget.NewList(func() int { return len(pages) }, func() fyne.CanvasObject { return widget.NewLabel("") }, func(i widget.ListItemID, o fyne.CanvasObject) { o.(*widget.Label).SetText(pages[i].title) })
		list.OnSelected = func(i widget.ListItemID) { show(pages[i].id) }
		list.Select(0)
		side := container.NewStack(canvas.NewRectangle(rgb(0x@@{brand.surface_hex})), list)
		split := container.NewHSplit(side, body)
		split.Offset = float64(sideW) / float64(winW)
		content = split
	}
	win.SetContent(content)
	win.Resize(fyne.NewSize(winW, winH))
	win.CenterOnScreen()
	win.ShowAndRun()
	return 0
}

func build(win fyne.Window, p page, icon string, show func(string)) fyne.CanvasObject {
	fields := map[string]input{}
	objects := make([]fyne.CanvasObject, 0, len(p.controls))
	for _, c := range p.controls {
		var o fyne.CanvasObject
		switch c.kind {
		case "heading":
			t := canvas.NewText(c.text, rgb(0x@@{brand.fg_hex}))
			t.TextSize, t.TextStyle = 24, fyne.TextStyle{Bold: true}
			o = t
		case "label":
			o = canvas.NewText(c.text, rgb(0x@@{brand.muted_hex}))
		case "input", "area":
			e := widget.NewEntry()
			if c.kind == "area" {
				e = widget.NewMultiLineEntry()
				e.TextStyle = fyne.TextStyle{Monospace: true}
			}
			e.SetText(c.value)
			fields[c.name] = input{func() string { return e.Text }, e.SetText}
			o = e
		case "select":
			s := widget.NewSelect(c.options, nil)
			if len(c.options) > 0 {
				s.SetSelectedIndex(0)
			}
			fields[c.name] = input{func() string { return s.Selected }, s.SetSelected}
			o = s
		case "check":
			k := widget.NewCheck(c.text, nil)
			fields[c.name] = input{func() string { return map[bool]string{true: "yes", false: "no"}[k.Checked] }, func(v string) { k.SetChecked(v == "yes") }}
			o = k
		case "button":
			b := widget.NewButton(c.text, func() { act(win, c, fields, show) })
			if c.value == "brand" {
				b.Importance = widget.HighImportance
			}
			o = b
		case "picture":
			i := canvas.NewImageFromFile(icon)
			i.FillMode = canvas.ImageFillContain
			o = i
		case "line":
			o = canvas.NewRectangle(rgb(0x@@{brand.line_hex}))
		default:
			o = canvas.NewRectangle(rgb(0x@@{brand.surface_hex}))
		}
		objects = append(objects, o)
	}
	return container.New(placed(p.controls), objects...)
}

// act runs what a button is bound to: run:ability, open:field, save:field, goto:screen...
func act(win fyne.Window, c control, fields map[string]input, show func(string)) {
	target, known := fields[c.arg]
	switch c.action {
@@if cmds
	case "run":
		args := map[string]string{}
		for name, f := range fields {
			if name != "output" {
				args[name] = f.get()
			}
		}
		out, ok := fields["output"]
		if ok {
			out.set("Working...")
		}
		go func() { // keeps the window responsive during slow jobs
			text, err := run(c.arg, args)
			if err != nil {
				text = "Error: " + err.Error()
			}
			fyne.Do(func() {
				if ok {
					out.set(text)
				} else {
					dialog.ShowInformation(appName, text, win)
				}
			})
		}()
@@end
	case "open":
		dialog.ShowFileOpen(func(f fyne.URIReadCloser, err error) {
			if err != nil || f == nil || !known {
				return
			}
			defer f.Close()
			if data, err := io.ReadAll(f); err == nil {
				target.set(string(data))
			}
		}, win)
	case "save":
		dialog.ShowFileSave(func(f fyne.URIWriteCloser, err error) {
			if err != nil || f == nil || !known {
				return
			}
			defer f.Close()
			if _, err := io.WriteString(f, target.get()); err != nil {
				dialog.ShowError(err, win)
			}
		}, win)
	case "copy":
		if known {
			fyne.CurrentApp().Clipboard().SetContent(target.get())
		}
	case "clear":
		for _, f := range fields {
			f.set("")
		}
	case "goto":
		show(c.arg)
	case "about":
		dialog.ShowInformation(appName, appName+" "+appVersion+"\n"+appAuthor, win)
	case "quit":
		fyne.CurrentApp().Quit()
	}
}
