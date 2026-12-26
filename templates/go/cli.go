package main

import (
	"fmt"
	"io"
	"os"
	"slices"
	"strings"
)

const prog = "@@{app.slug}"

func isTerminal(f *os.File) bool {
	st, err := f.Stat()
	return err == nil && st.Mode()&os.ModeCharDevice != 0
}

func paint(text, code string) string {
	if isTerminal(os.Stdout) && config("color", "auto") != "off" {
		return "\x1b[" + code + "m" + text + "\x1b[0m"
	}
	return text
}

func usage() string {
	width := 0
	for _, c := range commands {
		width = max(width, len(c.name)+2)
	}
	var b strings.Builder
	fmt.Fprintf(&b, "%s %s\n%s\n\nUsage: %s <command> [values] [--option value]\n\nCommands:\n", paint(appName, "1;38;2;@@{brand.primary_rgb}"), appVersion, appTagline, prog)
	for _, c := range commands {
		fmt.Fprintf(&b, "  %s%s\n", paint(fmt.Sprintf("%-*s", width, c.name), "1"), c.help)
	}
	fmt.Fprintf(&b, "\nRun '%s <command> --help' for the options of a command.\nLong text can come from a file (@name.txt) or from standard input (-).", prog)
	return b.String()
}

func commandHelp(c command) string {
	var b strings.Builder
	fmt.Fprintf(&b, "%s: %s", paint(c.name, "1"), c.help)
	if len(c.params) > 0 {
		b.WriteString("\n\nOptions:")
	}
	for _, p := range c.params {
		fmt.Fprintf(&b, "\n  --%-12s %s", p.name, p.label)
		if p.kind == "choice" {
			b.WriteString(" one of " + strings.Join(p.choices, ", "))
		} else if p.kind == "yesno" {
			b.WriteString(" (yes or no)")
		}
		if p.def != "" {
			b.WriteString(" [default: " + p.def + "]")
		}
	}
	return b.String()
}

// longValue resolves "-" (standard input) and "@file" for long text parameters.
func longValue(value string) (string, error) {
	if value == "-" {
		data, err := io.ReadAll(os.Stdin)
		return string(data), err
	}
	if name, ok := strings.CutPrefix(value, "@"); ok {
		data, err := os.ReadFile(name)
		return string(data), err
	}
	return value, nil
}

func fail(code int, format string, args ...any) int {
	fmt.Fprintf(os.Stderr, format+"\n", args...)
	return code
}

func cli(argv []string) int {
	if len(argv) == 0 || slices.Contains([]string{"-h", "--help", "help"}, argv[0]) {
		fmt.Println(usage())
		return 0
	}
	if argv[0] == "-v" || argv[0] == "--version" {
		fmt.Printf("%s %s\n%s\n", appName, appVersion, appAuthor)
		return 0
	}
	at := slices.IndexFunc(commands, func(c command) bool { return c.name == argv[0] || c.id == argv[0] })
	if at < 0 {
		return fail(2, "Unknown command: %s. Run '%s --help' to see all commands.", argv[0], prog)
	}
	c, args, rest := commands[at], map[string]string{}, argv[1:]
	for len(rest) > 0 {
		word := rest[0]
		rest = rest[1:]
		if word == "-h" || word == "--help" {
			fmt.Println(commandHelp(c))
			return 0
		}
		var p *param
		value := word
		if name, ok := strings.CutPrefix(word, "--"); ok && name != "" {
			var given bool
			name, value, given = strings.Cut(name, "=")
			name = strings.ReplaceAll(name, "-", "_")
			for i := range c.params {
				if c.params[i].name == name {
					p = &c.params[i]
				}
			}
			if p == nil {
				return fail(2, "Unknown option: --%s", name)
			}
			if !given {
				if p.kind == "yesno" && (len(rest) == 0 || rest[0] != "yes" && rest[0] != "no") {
					value = "yes"
				} else if len(rest) > 0 {
					value, rest = rest[0], rest[1:]
				}
			}
		} else {
			for i := range c.params {
				if _, used := args[c.params[i].name]; !used && p == nil {
					p = &c.params[i]
				}
			}
			if p == nil {
				return fail(2, "Too many values: %s", word)
			}
		}
		if p.kind == "long" {
			var err error
			if value, err = longValue(value); err != nil {
				return fail(1, "Cannot read %s: %v", value, err)
			}
		}
		args[p.name] = value
	}
	// Piped input feeds the first parameter when it is a long one and was not given.
	if len(c.params) > 0 && c.params[0].kind == "long" && !isTerminal(os.Stdin) {
		if _, given := args[c.params[0].name]; !given {
			args[c.params[0].name], _ = longValue("-")
		}
	}
	out, err := run(c.id, args)
	if err != nil {
		return fail(1, "%s%v", paint("Error: ", "1;31"), err)
	}
	fmt.Print(strings.TrimSuffix(out, "\n") + "\n")
	return 0
}
