package main

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
)

// root is the project folder: where @@{cfg.file} lives.
var root = findRoot()

func findRoot() string {
	dirs := []string{"."}
	if exe, err := os.Executable(); err == nil {
		dirs = append(dirs, filepath.Dir(exe), filepath.Dir(filepath.Dir(exe)))
	}
	for i := len(dirs) - 1; i >= 0; i-- {
		if _, err := os.Stat(filepath.Join(dirs[i], "@@{cfg.file}")); err == nil {
			return dirs[i]
		}
	}
	return "."
}

var settings = func() map[string]string {
	data, _ := os.ReadFile(filepath.Join(root, "@@{cfg.file}"))
	return parseConfig(string(data))
}()

var configLine = regexp.MustCompile(`^["']?([\w.-]+)["']?\s*[:=]\s*(.*)$`)

// parseConfig reads flat JSON, YAML, TOML, INI and .env files, so the format can change
// without new modules.
func parseConfig(text string) map[string]string {
	values := map[string]string{}
	for _, line := range strings.Split(text, "\n") {
		line = strings.TrimSuffix(strings.TrimSpace(line), ",")
		if m := configLine.FindStringSubmatch(line); m != nil && !strings.HasPrefix(line, "//") {
			values[strings.ToLower(m[1])] = strings.Trim(m[2], `"'`)
		}
	}
	return values
}

// config returns a setting. The environment wins: port -> APP_PORT.
func config(key, fallback string) string {
	if v, ok := os.LookupEnv("APP_" + strings.ToUpper(key)); ok {
		return v
	}
	if v, ok := settings[key]; ok {
		return v
	}
	return fallback
}
