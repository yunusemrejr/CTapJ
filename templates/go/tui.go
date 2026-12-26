package main

import (
	"bufio"
	"fmt"
	"os"
	"os/exec"
	"strconv"
	"strings"
	"time"
	"unicode/utf8"
)

// Full-screen terminal interface. Uses ANSI escape codes and the system's stty command.

const (
	bar      = "\x1b[48;2;@@{brand.primary_rgb}m\x1b[38;2;@@{brand.on_primary_rgb}m"
	pickTint = "\x1b[1;38;2;@@{brand.accent_rgb}m"
	dim      = "\x1b[2m"
	bold     = "\x1b[1m"
	off      = "\x1b[0m"
	menu     = 28
)

type screen struct {
	pick, top, cols, rows int
	out                   []string
	onOutput              bool
	prompt                string
	keys                  chan string
}

func stty(args ...string) (string, error) {
	c := exec.Command("stty", args...)
	c.Stdin = os.Stdin
	out, err := c.Output()
	return strings.TrimSpace(string(out)), err
}

// readKeys turns raw bytes into key names. A lone Esc is told apart from an arrow key by time.
func readKeys(keys chan<- string) {
	raw := make(chan byte, 64)
	go func() {
		in := bufio.NewReader(os.Stdin)
		for {
			b, err := in.ReadByte()
			if err != nil {
				close(raw)
				return
			}
			raw <- b
		}
	}()
	names := map[byte]string{'\r': "enter", '\n': "enter", '\t': "tab", 0x7f: "back", 8: "back", 3: "quit", 4: "quit"}
	arrows := map[string]string{"[A": "up", "[B": "down", "OA": "up", "OB": "down", "[5~": "pgup", "[6~": "pgdn"}
	for b := range raw {
		if b == 0x1b {
			seq := ""
			for wait := true; wait; {
				select {
				case c := <-raw:
					seq += string(rune(c))
					wait = !(c >= 'A' && c <= 'Z' && c != 'O' || c == '~') && len(seq) < 8
				case <-time.After(40 * time.Millisecond):
					wait = false
				}
			}
			if seq == "" {
				keys <- "esc"
			} else {
				keys <- arrows[seq]
			}
			continue
		}
		if n, ok := names[b]; ok {
			keys <- n
			continue
		}
		buf := []byte{b}
		for !utf8.FullRune(buf) && len(buf) < 4 {
			buf = append(buf, <-raw)
		}
		keys <- string(buf)
	}
	close(keys)
}

func fit(s string, n int) string {
	r := []rune(s)
	if len(r) > n {
		return string(r[:n])
	}
	return s
}

func pad(s string, n int) string {
	s = fit(s, n)
	return s + strings.Repeat(" ", n-utf8.RuneCountInString(s))
}

func (s *screen) draw() {
	s.rows, s.cols = 24, 80
	if size, err := stty("size"); err == nil {
		if r, c, ok := strings.Cut(size, " "); ok {
			s.rows, _ = strconv.Atoi(r)
			s.cols, _ = strconv.Atoi(c)
		}
	}
	body, right := s.rows-3, max(10, s.cols-menu-3)
	c := commands[s.pick]
	detail := []string{bold + c.title + off, dim + fit(c.help, right) + off, ""}
	if len(s.out) == 0 {
		detail = append(detail, "Press Enter to start.")
	} else {
		for _, line := range s.out[s.top:] {
			detail = append(detail, fit(line, right))
		}
	}
	first := max(0, s.pick-body+1)
	var b strings.Builder
	b.WriteString("\x1b[H" + bar + pad(" "+appName+"  "+appTagline, s.cols) + off)
	for y := range body {
		i, left, tint, text := first+y, "", "", ""
		if i < len(commands) {
			left = "  " + commands[i].title
			if i == s.pick {
				left, tint = "> "+commands[i].title, pickTint
			}
		}
		if y < len(detail) {
			text = detail[y]
		}
		b.WriteString("\r\n" + tint + pad(left, menu) + off + dim + " | " + off + text + "\x1b[K")
	}
	foot := s.prompt
	if foot == "" {
		foot = dim + "Up/Down choose   Enter run   Tab result   q quit" + off
		if s.onOutput {
			foot = dim + "Up/Down scroll   Esc back to the menu   q quit" + off
		}
	}
	b.WriteString("\r\n" + dim + strings.Repeat("-", s.cols) + off + "\r\n" + foot + "\x1b[K")
	fmt.Print(b.String())
}

func (s *screen) ask(label, text string) (string, bool) {
	for {
		shown := []rune(text)
		if room := max(8, s.cols-len(label)-4); len(shown) > room {
			shown = shown[len(shown)-room:]
		}
		s.prompt = pickTint + label + ":" + off + " " + string(shown) + "\x1b[7m \x1b[0m"
		s.draw()
		key, open := <-s.keys
		switch {
		case key == "enter":
			return text, true
		case !open || key == "esc" || key == "quit":
			return "", false
		case key == "back":
			if r := []rune(text); len(r) > 0 {
				text = string(r[:len(r)-1])
			}
		case utf8.RuneCountInString(key) == 1:
			text += key
		}
	}
}

func (s *screen) start() {
	c, args := commands[s.pick], map[string]string{}
	for _, p := range c.params {
		hint := map[string]string{"choice": " (" + strings.Join(p.choices, "/") + ")", "yesno": " (yes/no)", "long": " (or @file)"}[p.kind]
		value, ok := s.ask(p.label+hint, p.def)
		s.prompt = ""
		if !ok {
			return
		}
		if p.kind == "long" {
			if name, file := strings.CutPrefix(value, "@"); file {
				data, err := os.ReadFile(name)
				if err != nil {
					s.out, s.top = []string{"Cannot read " + name}, 0
					return
				}
				value = string(data)
			} else {
				value = strings.ReplaceAll(value, `\n`, "\n")
			}
		}
		args[p.name] = value
	}
	s.prompt = "Working..."
	s.draw()
	out, err := run(c.id, args)
	if err != nil {
		out = "Error: " + err.Error()
	}
	s.out = strings.Split(strings.NewReplacer("\t", "    ", "\r", "").Replace(strings.TrimSuffix(out, "\n")), "\n")
	s.prompt, s.top, s.onOutput = "", 0, true
}

func (s *screen) loop() {
	for {
		s.draw()
		key, open := <-s.keys
		page, step := s.rows-6, 0
		switch key {
		case "quit", "q":
			return
		case "esc":
			s.onOutput = false
		case "tab":
			s.onOutput = !s.onOutput && len(s.out) > 0
		case "enter":
			s.start()
		case "up", "k":
			step = -1
		case "down", "j":
			step = 1
		case "pgup":
			step = -page
		case "pgdn":
			step = page
		}
		if !open {
			return
		}
		if s.onOutput {
			s.top = max(0, min(s.top+step, len(s.out)-page))
		} else if step != 0 {
			s.pick = max(0, min(s.pick+step, len(commands)-1))
			s.out, s.top = nil, 0
		}
	}
}

func tui() int {
	saved, err := stty("-g")
	if err != nil {
		return plain()
	}
	if _, err := stty("raw", "-echo"); err != nil {
		return plain()
	}
	fmt.Print("\x1b[?1049h\x1b[?25l\x1b[2J")
	defer func() {
		_, _ = stty(saved)
		fmt.Print("\x1b[?25h\x1b[?1049l")
	}()
	s := &screen{keys: make(chan string, 64)}
	go readKeys(s.keys)
	s.loop()
	return 0
}

// plain is a numbered menu for terminals without stty, like the Windows console.
func plain() int {
	in := bufio.NewScanner(os.Stdin)
	for {
		fmt.Printf("\n%s\n", appName)
		for i, c := range commands {
			fmt.Printf("%3d  %s\n", i+1, c.title)
		}
		fmt.Print("Number, or q to quit: ")
		if !in.Scan() || strings.TrimSpace(in.Text()) == "q" {
			return 0
		}
		n, _ := strconv.Atoi(strings.TrimSpace(in.Text()))
		if n < 1 || n > len(commands) {
			continue
		}
		args := map[string]string{}
		for _, p := range commands[n-1].params {
			fmt.Printf("%s [%s]: ", p.label, p.def)
			if !in.Scan() {
				return 0
			}
			if v := in.Text(); v != "" {
				args[p.name] = strings.ReplaceAll(v, `\n`, "\n")
			}
		}
		out, err := run(commands[n-1].id, args)
		if err != nil {
			out = "Error: " + err.Error()
		}
		fmt.Println(out)
	}
}
