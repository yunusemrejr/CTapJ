package main

// What @@{app.name|comment} can do.
//
// Every ability is a plain function that takes text and returns text. The commands table
// describes them, so the interface can list, document and call them. To add your own:
// write a function, then add an entry to commands.

import (
@@if need.json
	"bytes"
@@end
@@if need.sha
	"crypto/sha256"
@@end
@@if use.base64_encode || use.base64_decode
	"encoding/base64"
@@end
@@if need.csv
	"encoding/csv"
@@end
@@if need.sha
	"encoding/hex"
@@end
@@if need.json
	"encoding/json"
@@end
	"errors"
@@if need.json || need.csv || need.walk || need.notes || use.http_request || use.port_scan || use.dns_lookup || use.markdown_to_html || use.text_stats || use.system_info
	"fmt"
@@end
@@if use.markdown_to_html
	"html"
@@end
@@if use.http_request || use.hash_file
	"io"
@@end
@@if need.walk
	"io/fs"
@@end
@@if use.csv_stats
	"math"
@@end
@@if use.port_scan || use.dns_lookup
	"net"
@@end
@@if use.http_request
	"net/http"
@@end
@@if use.url_encode
	"net/url"
@@end
@@if need.walk || use.hash_file || need.notes || use.system_info
	"os"
@@end
@@if need.walk || need.notes
	"path/filepath"
@@end
@@if use.markdown_to_html || use.json_to_yaml
	"regexp"
@@end
@@if use.system_info
	"runtime"
@@end
@@if use.sort_lines || use.csv_sort || use.disk_usage || use.port_scan || use.dns_lookup || use.find_files || need.walk
	"sort"
@@end
@@if need.csv || use.port_scan || use.timestamp || use.note_remove
	"strconv"
@@end
@@if need.params || need.notes || use.system_info
	"strings"
@@end
@@if use.port_scan
	"sync"
@@end
@@if use.http_request || use.port_scan || use.timestamp
	"time"
@@end
@@if use.text_stats
	"unicode/utf8"
@@end
)

type param struct {
	name, label, kind, def string
	choices                []string
}

type command struct {
	id, name, title, help string
	params                []param
	run                   func(a map[string]string) (string, error)
}
@@if use.find_files || use.search_text || use.port_scan

const limit = 2000 // most lines any search returns
@@end
@@if need.walk || use.hash_file

func homePath(path string) string {
	if path == "~" || strings.HasPrefix(path, "~/") {
		if home, err := os.UserHomeDir(); err == nil {
			return home + path[1:]
		}
	}
	return path
}
@@end
@@if need.walk

// filesIn lists every regular file below a folder, skipping hidden folders and links.
func filesIn(folder string) ([]string, error) {
	if folder == "" {
		folder = "."
	}
	folder = homePath(folder)
	if st, err := os.Stat(folder); err != nil || !st.IsDir() {
		return nil, fmt.Errorf("Folder not found: %s", folder)
	}
	var files, dirs []string
	entries, _ := os.ReadDir(folder)
	sort.Slice(entries, func(i, j int) bool { return entries[i].Name() < entries[j].Name() })
	for _, e := range entries {
		path := filepath.Join(folder, e.Name())
		if e.Type().IsRegular() {
			files = append(files, path)
		} else if e.Type()&fs.ModeType == fs.ModeDir && !strings.HasPrefix(e.Name(), ".") {
			dirs = append(dirs, path)
		}
	}
	for _, d := range dirs {
		inner, err := filesIn(d)
		if err == nil {
			files = append(files, inner...)
		}
	}
	return files, nil
}
@@end
@@if use.find_files || use.disk_usage

func fileSize(path string) int64 {
	if st, err := os.Stat(path); err == nil {
		return st.Size()
	}
	return 0
}

func sizeText(n int64) string {
	if n < 1024 {
		return fmt.Sprintf("%d B", n)
	}
	f, units, i := float64(n), []string{"KB", "MB", "GB", "TB"}, -1
	for f >= 1024 && i < 3 {
		f /= 1024
		i++
	}
	return fmt.Sprintf("%.1f %s", f, units[i])
}
@@end
@@if use.search_text || use.replace_in_files

// readText returns the content of a text file; binary and unreadable files give ok = false.
func readText(path string) (text string, ok bool) {
	data, err := os.ReadFile(path)
	if err != nil || strings.Contains(string(data[:min(len(data), 4096)]), "\x00") {
		return "", false
	}
	return string(data), true
}
@@end
@@if need.json

// node is a JSON value that remembers the order of its members.
type node struct {
	kind byte // '{', '[' or 'v' for a single value
	raw  string
	text string
	str  bool
	keys []string
	kids []node
}

func quoteJSON(s string) string {
	var b bytes.Buffer
	e := json.NewEncoder(&b)
	e.SetEscapeHTML(false)
	_ = e.Encode(s)
	return strings.TrimSuffix(b.String(), "\n")
}
@@end
@@if use.json_format || use.json_to_yaml || use.json_to_csv

func parseJSON(text string) (node, error) {
	d := json.NewDecoder(strings.NewReader(text))
	d.UseNumber()
	n, err := readNode(d)
	if err == nil && d.More() {
		err = errors.New("extra text after the end")
	}
	if err != nil {
		return n, fmt.Errorf("This is not valid JSON: %v", err)
	}
	return n, nil
}

func readNode(d *json.Decoder) (node, error) {
	t, err := d.Token()
	if err != nil {
		return node{}, err
	}
	switch v := t.(type) {
	case json.Delim:
		n := node{kind: byte(v)}
		for d.More() {
			if v == '{' {
				k, err := d.Token()
				if err != nil {
					return n, err
				}
				n.keys = append(n.keys, k.(string))
			}
			kid, err := readNode(d)
			if err != nil {
				return n, err
			}
			n.kids = append(n.kids, kid)
		}
		_, err = d.Token()
		return n, err
	case string:
		return node{kind: 'v', raw: quoteJSON(v), text: v, str: true}, nil
	case nil:
		return node{kind: 'v', raw: "null"}, nil
	default:
		return node{kind: 'v', raw: fmt.Sprint(v), text: fmt.Sprint(v)}, nil
	}
}
@@end
@@if use.json_format || use.csv_to_json || use.json_to_csv

// write renders the value; an empty indent gives the compact form.
func (n node) write(indent, pad string) string {
	if n.kind == 'v' {
		return n.raw
	}
	end := map[byte]string{'{': "}", '[': "]"}[n.kind]
	if len(n.kids) == 0 {
		return string(n.kind) + end
	}
	parts, sep := make([]string, len(n.kids)), ","
	for i, k := range n.kids {
		if n.kind == '{' {
			parts[i] = quoteJSON(n.keys[i]) + ":"
			if indent != "" {
				parts[i] += " "
			}
		}
		parts[i] += k.write(indent, pad+indent)
	}
	if indent == "" {
		return string(n.kind) + strings.Join(parts, sep) + end
	}
	return string(n.kind) + "\n" + pad + indent + strings.Join(parts, ",\n"+pad+indent) + "\n" + pad + end
}
@@end
@@if need.csv

// table splits text into header and rows. The separator is detected.
func table(text string) (head []string, rows [][]string, err error) {
	first, _, _ := strings.Cut(text, "\n")
	r := csv.NewReader(strings.NewReader(text))
	for _, c := range ",;\t" {
		if strings.Count(first, string(c)) > strings.Count(first, string(r.Comma)) {
			r.Comma = c
		}
	}
	r.FieldsPerRecord, r.LazyQuotes = -1, true
	rows, err = r.ReadAll()
	if err != nil {
		return nil, nil, fmt.Errorf("The table could not be read: %v", err)
	}
	if len(rows) == 0 {
		return nil, nil, errors.New("Paste a table with a header row first.")
	}
	head = rows[0]
	for i := range rows {
		for len(rows[i]) < len(head) {
			rows[i] = append(rows[i], "")
		}
	}
	return head, rows[1:], nil
}

func number(s string) (float64, bool) {
	n, err := strconv.ParseFloat(s, 64)
	return n, err == nil
}
@@end
@@if use.json_to_csv || use.csv_filter || use.csv_sort

func writeCSV(head []string, rows [][]string) string {
	var b strings.Builder
	w := csv.NewWriter(&b)
	_ = w.Write(head)
	_ = w.WriteAll(rows)
	return b.String()
}
@@end
@@if use.csv_filter || use.csv_sort

func column(head []string, name string) (int, error) {
	for i, h := range head {
		if strings.EqualFold(strings.TrimSpace(h), strings.TrimSpace(name)) {
			return i, nil
		}
	}
	return 0, fmt.Errorf("No column named '%s'. Columns: %s", name, strings.Join(head, ", "))
}
@@end
@@if use.http_request

func httpRequest(a map[string]string) (string, error) {
	url := a["url"]
	if !strings.Contains(url, "://") {
		url = "https://" + url
	}
	if !strings.HasPrefix(url, "http://") && !strings.HasPrefix(url, "https://") {
		return "", errors.New("Only http and https addresses are supported.")
	}
	req, err := http.NewRequest(strings.ToUpper(a["method"]), url, strings.NewReader(a["body"]))
	if err != nil {
		return "", err
	}
	req.Header.Set("User-Agent", "@@{app.slug}/@@{app.version|json}")
	if b := a["body"]; b != "" {
		req.Header.Set("Content-Type", "text/plain")
		if b[0] == '{' || b[0] == '[' {
			req.Header.Set("Content-Type", "application/json")
		}
	}
	for _, line := range strings.Split(a["headers"], "\n") {
		if name, value, ok := strings.Cut(line, ":"); ok {
			req.Header.Set(strings.TrimSpace(name), strings.TrimSpace(value))
		}
	}
	client := http.Client{Timeout: 30 * time.Second}
	res, err := client.Do(req)
	if err != nil {
		return "", fmt.Errorf("Request failed: %v", err)
	}
	defer res.Body.Close()
	body, err := io.ReadAll(io.LimitReader(res.Body, 5_000_000))
	var head strings.Builder
	_ = res.Header.Write(&head)
	return fmt.Sprintf("HTTP %s\n%s\n%s", res.Status, strings.ReplaceAll(head.String(), "\r\n", "\n"), body), err
}
@@end
@@if use.port_scan

func portScan(a map[string]string) (string, error) {
	var wanted, open []int
	for _, part := range strings.Split(strings.ReplaceAll(a["ports"], " ", ""), ",") {
		if part == "" {
			continue
		}
		lo, hi, ranged := strings.Cut(part, "-")
		low, err := strconv.Atoi(lo)
		if err != nil {
			return "", fmt.Errorf("Not a port: %s", part)
		}
		high := low
		if ranged {
			if high, err = strconv.Atoi(hi); err != nil {
				return "", fmt.Errorf("Not a port: %s", part)
			}
		}
		for p := low; p <= high && len(wanted) < limit; p++ {
			if p > 0 && p < 65536 {
				wanted = append(wanted, p)
			}
		}
	}
	ip, err := net.ResolveIPAddr("ip4", strings.TrimSpace(a["host"]))
	if err != nil {
		return "", fmt.Errorf("No address found for %s", a["host"])
	}
	var mu sync.Mutex
	var wg sync.WaitGroup
	slots := make(chan struct{}, 128)
	for _, p := range wanted {
		wg.Add(1)
		slots <- struct{}{}
		go func() {
			defer func() { <-slots; wg.Done() }()
			if c, err := net.DialTimeout("tcp", net.JoinHostPort(ip.String(), strconv.Itoa(p)), 600*time.Millisecond); err == nil {
				c.Close()
				mu.Lock()
				open = append(open, p)
				mu.Unlock()
			}
		}()
	}
	wg.Wait()
	sort.Ints(open)
	var b strings.Builder
	for _, p := range open {
		fmt.Fprintf(&b, "%d\topen\n", p)
	}
	fmt.Fprintf(&b, "%d of %d ports open on %s (%s)", len(open), len(wanted), a["host"], ip)
	return b.String(), nil
}
@@end
@@if use.dns_lookup

func dnsLookup(a map[string]string) (string, error) {
	found, err := net.LookupHost(strings.TrimSpace(a["host"]))
	if err != nil {
		return "", fmt.Errorf("No address found for %s", a["host"])
	}
	sort.Strings(found)
	return strings.Join(found, "\n"), nil
}
@@end
@@if use.find_files

func findFiles(a map[string]string) (string, error) {
	files, err := filesIn(a["dir"])
	if err != nil {
		return "", err
	}
	var hits []string
	for _, path := range files {
		if strings.Contains(strings.ToLower(filepath.Base(path)), strings.ToLower(a["pattern"])) && len(hits) < limit {
			hits = append(hits, path+"\t"+sizeText(fileSize(path)))
		}
	}
	return strings.Join(append(hits, fmt.Sprintf("%d files", len(hits))), "\n"), nil
}
@@end
@@if use.search_text

func searchText(a map[string]string) (string, error) {
	if a["query"] == "" {
		return "", errors.New("Enter the text to search for.")
	}
	files, err := filesIn(a["dir"])
	if err != nil {
		return "", err
	}
	var hits []string
	for _, path := range files {
		text, ok := readText(path)
		if !ok || !strings.Contains(text, a["query"]) {
			continue
		}
		for i, line := range strings.Split(text, "\n") {
			if strings.Contains(line, a["query"]) && len(hits) < limit {
				short := []rune(strings.TrimSpace(line))
				hits = append(hits, fmt.Sprintf("%s:%d: %s", path, i+1, string(short[:min(len(short), 200)])))
			}
		}
	}
	return strings.Join(append(hits, fmt.Sprintf("%d matches", len(hits))), "\n"), nil
}
@@end
@@if use.bulk_rename

func bulkRename(a map[string]string) (string, error) {
	if a["find"] == "" || strings.Contains(a["replace"], "/") {
		return "", errors.New("Enter the text to find. The new text cannot contain a slash.")
	}
	files, err := filesIn(a["dir"])
	if err != nil {
		return "", err
	}
	var lines []string
	count, done := 0, "would be renamed. Turn on 'Apply changes' to do it."
	for _, path := range files {
		name := filepath.Base(path)
		if !strings.Contains(name, a["find"]) {
			continue
		}
		name = strings.ReplaceAll(name, a["find"], a["replace"])
		target := filepath.Join(filepath.Dir(path), name)
		if _, err := os.Lstat(target); err == nil {
			lines = append(lines, "skipped, already exists: "+target)
			continue
		}
		lines = append(lines, path+" -> "+name)
		count++
		if a["apply"] == "yes" {
			if err := os.Rename(path, target); err != nil {
				return "", err
			}
		}
	}
	if a["apply"] == "yes" {
		done = "renamed"
	}
	return strings.Join(append(lines, fmt.Sprintf("%d files %s", count, done)), "\n"), nil
}
@@end
@@if use.replace_in_files

func replaceInFiles(a map[string]string) (string, error) {
	if a["find"] == "" {
		return "", errors.New("Enter the text to find.")
	}
	files, err := filesIn(a["dir"])
	if err != nil {
		return "", err
	}
	var lines []string
	total, done := 0, "would be replaced. Turn on 'Apply changes' to do it."
	for _, path := range files {
		text, ok := readText(path)
		count := strings.Count(text, a["find"])
		if !ok || count == 0 {
			continue
		}
		lines = append(lines, fmt.Sprintf("%s: %d", path, count))
		total += count
		if a["apply"] == "yes" {
			if err := os.WriteFile(path, []byte(strings.ReplaceAll(text, a["find"], a["replace"])), 0o644); err != nil {
				return "", err
			}
		}
	}
	if a["apply"] == "yes" {
		done = "replaced"
	}
	return strings.Join(append(lines, fmt.Sprintf("%d matches %s", total, done)), "\n"), nil
}
@@end
@@if use.hash_file

func hashFile(a map[string]string) (string, error) {
	f, err := os.Open(homePath(a["path"]))
	if err != nil {
		return "", err
	}
	defer f.Close()
	h := sha256.New()
	if _, err := io.Copy(h, f); err != nil {
		return "", err
	}
	return hex.EncodeToString(h.Sum(nil)) + "  " + a["path"], nil
}
@@end
@@if use.disk_usage

func diskUsage(a map[string]string) (string, error) {
	files, err := filesIn(a["dir"])
	if err != nil {
		return "", err
	}
	base, sizes, names, total := homePath(a["dir"]), map[string]int64{}, []string{}, int64(0)
	for _, path := range files {
		rel, _ := filepath.Rel(base, path)
		name, rest, _ := strings.Cut(filepath.ToSlash(rel), "/")
		if rest != "" {
			name += "/"
		}
		if _, ok := sizes[name]; !ok {
			names = append(names, name)
		}
		n := fileSize(path)
		sizes[name] += n
		total += n
	}
	sort.SliceStable(names, func(i, j int) bool { return sizes[names[i]] > sizes[names[j]] })
	var b strings.Builder
	for _, name := range names {
		fmt.Fprintf(&b, "%10s  %s\n", sizeText(sizes[name]), name)
	}
	fmt.Fprintf(&b, "%10s  total", sizeText(total))
	return b.String(), nil
}
@@end
@@if use.json_format

func jsonFormat(a map[string]string) (string, error) {
	n, err := parseJSON(a["text"])
	if err != nil {
		return "", err
	}
	return n.write("  ", ""), nil
}
@@end
@@if use.markdown_to_html

var (
	mdHeading = regexp.MustCompile(`^(#{1,6})\s+(.*)`)
	mdItem    = regexp.MustCompile(`^\s*[-*]\s+(.*)`)
	mdInline  = []struct {
		find    *regexp.Regexp
		replace string
	}{
		{regexp.MustCompile("`([^`]+)`"), "<code>$1</code>"},
		{regexp.MustCompile(`\*\*([^*]+)\*\*`), "<strong>$1</strong>"},
		{regexp.MustCompile(`\*([^*]+)\*`), "<em>$1</em>"},
		{regexp.MustCompile(`\[([^\]]+)\]\(((?:https?:|/|#|mailto:)[^)\s]*)\)`), `<a href="$2">$1</a>`},
	}
)

func markdownToHTML(a map[string]string) (string, error) {
	inline := func(s string) string {
		s = html.EscapeString(s)
		for _, r := range mdInline {
			s = r.find.ReplaceAllString(s, r.replace)
		}
		return s
	}
	var out, para []string
	inList, inCode := false, false
	flush := func() {
		if para != nil {
			out = append(out, "<p>"+inline(strings.Join(para, " "))+"</p>")
		}
		if inList {
			out = append(out, "</ul>")
		}
		para, inList = nil, false
	}
	for _, line := range strings.Split(strings.TrimSuffix(a["text"], "\n"), "\n") {
		if strings.HasPrefix(line, "```") {
			flush()
			if inCode {
				out = append(out, "</code></pre>")
			} else {
				out = append(out, "<pre><code>")
			}
			inCode = !inCode
		} else if inCode {
			out = append(out, html.EscapeString(line))
		} else if m := mdHeading.FindStringSubmatch(line); m != nil {
			flush()
			out = append(out, fmt.Sprintf("<h%d>%s</h%d>", len(m[1]), inline(m[2]), len(m[1])))
		} else if m := mdItem.FindStringSubmatch(line); m != nil {
			if !inList {
				flush()
				out = append(out, "<ul>")
				inList = true
			}
			out = append(out, "<li>"+inline(m[1])+"</li>")
		} else if s := strings.TrimSpace(line); s != "" {
			para = append(para, s)
		} else {
			flush()
		}
	}
	flush()
	return strings.Join(out, "\n"), nil
}
@@end
@@if use.text_stats

func textStats(a map[string]string) (string, error) {
	t, lines := a["text"], 0
	if t != "" {
		lines = strings.Count(strings.TrimSuffix(t, "\n"), "\n") + 1
	}
	words := len(strings.Fields(t))
	return fmt.Sprintf("Lines\t%d\nWords\t%d\nCharacters\t%d\nBytes\t%d\nReading time\t%d min", lines, words, utf8.RuneCountInString(t), len(t), max(1, (words+110)/220)), nil
}
@@end
@@if use.sort_lines

func sortLines(a map[string]string) (string, error) {
	lines := strings.Split(strings.TrimSuffix(a["text"], "\n"), "\n")
	sort.Strings(lines)
	if a["unique"] == "yes" {
		kept := lines[:0]
		for i, l := range lines {
			if i == 0 || l != lines[i-1] {
				kept = append(kept, l)
			}
		}
		lines = kept
	}
	return strings.Join(lines, "\n"), nil
}
@@end
@@if use.json_to_yaml

var (
	yamlPlain = regexp.MustCompile(`^[A-Za-z_][A-Za-z0-9_ ./@-]*$`)
	yamlWord  = regexp.MustCompile(`(?i)^(true|false|null|yes|no|on|off)$`)
)

func yamlScalar(n node) string {
	if n.kind != 'v' {
		return map[byte]string{'{': "{}", '[': "[]"}[n.kind]
	}
	if n.str && yamlPlain.MatchString(n.text) && strings.TrimSpace(n.text) == n.text && !yamlWord.MatchString(n.text) {
		return n.text
	}
	return n.raw
}

func yamlLines(n node, pad string) []string {
	var out []string
	for i, k := range n.kids {
		lead := "-"
		if n.kind == '{' {
			lead = yamlScalar(node{kind: 'v', raw: quoteJSON(n.keys[i]), text: n.keys[i], str: true}) + ":"
		}
		if len(k.kids) == 0 {
			out = append(out, pad+lead+" "+yamlScalar(k))
			continue
		}
		inner := yamlLines(k, pad+"  ")
		if n.kind == '[' { // put the first member next to the dash
			inner[0] = pad + "- " + strings.TrimLeft(inner[0], " ")
		} else {
			out = append(out, pad+lead)
		}
		out = append(out, inner...)
	}
	return out
}

func jsonToYAML(a map[string]string) (string, error) {
	n, err := parseJSON(a["text"])
	if err != nil {
		return "", err
	}
	if len(n.kids) == 0 {
		return yamlScalar(n), nil
	}
	return strings.Join(yamlLines(n, ""), "\n"), nil
}
@@end
@@if use.csv_to_json

func csvToJSON(a map[string]string) (string, error) {
	head, rows, err := table(a["text"])
	if err != nil {
		return "", err
	}
	list := node{kind: '['}
	for _, r := range rows {
		obj := node{kind: '{', keys: head}
		for i := range head {
			raw := quoteJSON(r[i])
			// Numbers stay numbers, except codes with leading zeros like 007.
			if json.Valid([]byte(r[i])) {
				if _, ok := number(r[i]); ok {
					raw = r[i]
				}
			}
			obj.kids = append(obj.kids, node{kind: 'v', raw: raw})
		}
		list.kids = append(list.kids, obj)
	}
	return list.write("  ", ""), nil
}
@@end
@@if use.json_to_csv

func jsonToCSV(a map[string]string) (string, error) {
	n, err := parseJSON(a["text"])
	if err != nil {
		return "", err
	}
	var head []string
	at := map[string]int{}
	for _, k := range n.kids {
		if n.kind != '[' || k.kind != '{' {
			return "", errors.New(`Expected an array of objects, like [{"name": "Ada"}].`)
		}
		for _, key := range k.keys {
			if _, ok := at[key]; !ok {
				at[key] = len(head)
				head = append(head, key)
			}
		}
	}
	rows := make([][]string, len(n.kids))
	for i, k := range n.kids {
		rows[i] = make([]string, len(head))
		for j, v := range k.kids {
			cell := v.text
			if v.kind != 'v' {
				cell = v.write("", "")
			}
			rows[i][at[k.keys[j]]] = cell
		}
	}
	return writeCSV(head, rows), nil
}
@@end
@@if use.base64_encode

func base64Encode(a map[string]string) (string, error) {
	return base64.StdEncoding.EncodeToString([]byte(a["text"])), nil
}
@@end
@@if use.base64_decode

func base64Decode(a map[string]string) (string, error) {
	out, err := base64.StdEncoding.DecodeString(strings.Join(strings.Fields(a["text"]), ""))
	if err != nil {
		return "", errors.New("This is not valid Base64.")
	}
	return string(out), nil
}
@@end
@@if use.url_encode

func urlEncode(a map[string]string) (string, error) {
	return strings.ReplaceAll(url.QueryEscape(a["text"]), "+", "%20"), nil
}
@@end
@@if use.hash_text

func hashText(a map[string]string) (string, error) {
	sum := sha256.Sum256([]byte(a["text"]))
	return hex.EncodeToString(sum[:]), nil
}
@@end
@@if use.timestamp

func timestamp(a map[string]string) (string, error) {
	v := strings.TrimSpace(a["value"])
	if n, err := strconv.ParseInt(v, 10, 64); err == nil {
		return time.Unix(n, 0).UTC().Format("2006-01-02 15:04:05 UTC"), nil
	}
	for _, layout := range []string{"2006-01-02 15:04:05", "2006-01-02T15:04:05", "2006-01-02 15:04", "2006-01-02"} {
		if t, err := time.Parse(layout, strings.TrimSuffix(v, " UTC")); err == nil {
			return strconv.FormatInt(t.Unix(), 10), nil
		}
	}
	return "", errors.New("Use Unix seconds or YYYY-MM-DD HH:MM:SS.")
}
@@end
@@if use.csv_stats

func csvStats(a map[string]string) (string, error) {
	head, rows, err := table(a["text"])
	if err != nil {
		return "", err
	}
	out := []string{"column\tfilled\tempty\tmin\tmax\tmean"}
	for i, name := range head {
		filled, numbers, sum := 0, 0, 0.0
		low, high, minN, maxN := "", "", math.Inf(1), math.Inf(-1)
		for _, r := range rows {
			c := r[i]
			if c == "" {
				continue
			}
			if filled == 0 || c < low {
				low = c
			}
			if filled == 0 || c > high {
				high = c
			}
			filled++
			if n, ok := number(c); ok {
				numbers++
				sum += n
				minN, maxN = min(minN, n), max(maxN, n)
			}
		}
		mean := "-"
		if filled > 0 && numbers == filled {
			low, high, mean = fmt.Sprintf("%g", minN), fmt.Sprintf("%g", maxN), fmt.Sprintf("%.4g", sum/float64(numbers))
		}
		out = append(out, fmt.Sprintf("%s\t%d\t%d\t%s\t%s\t%s", name, filled, len(rows)-filled, low, high, mean))
	}
	return strings.Join(append(out, fmt.Sprintf("%d rows", len(rows))), "\n"), nil
}
@@end
@@if use.csv_filter

func csvFilter(a map[string]string) (string, error) {
	head, rows, err := table(a["text"])
	if err != nil {
		return "", err
	}
	i, err := column(head, a["column"])
	if err != nil {
		return "", err
	}
	var kept [][]string
	for _, r := range rows {
		if strings.Contains(strings.ToLower(r[i]), strings.ToLower(a["contains"])) {
			kept = append(kept, r)
		}
	}
	return writeCSV(head, kept), nil
}
@@end
@@if use.csv_sort

func csvSort(a map[string]string) (string, error) {
	head, rows, err := table(a["text"])
	if err != nil {
		return "", err
	}
	i, err := column(head, a["column"])
	if err != nil {
		return "", err
	}
	less := func(x, y string) bool { // numbers first, in numeric order, then text
		m, okM := number(x)
		n, okN := number(y)
		if okM && okN {
			return m < n
		}
		if okM != okN {
			return okM
		}
		return strings.ToLower(x) < strings.ToLower(y)
	}
	sort.SliceStable(rows, func(p, q int) bool {
		if a["order"] == "desc" {
			return less(rows[q][i], rows[p][i])
		}
		return less(rows[p][i], rows[q][i])
	})
	return writeCSV(head, rows), nil
}
@@end
@@if use.system_info

func systemInfo(map[string]string) (string, error) {
	host, _ := os.Hostname()
	dir, _ := os.Getwd()
	return fmt.Sprintf("System\t%s\nMachine\t%s\nProcessors\t%d\nHost\t%s\nRuntime\tGo %s\nFolder\t%s", runtime.GOOS, runtime.GOARCH, runtime.NumCPU(), host, strings.TrimPrefix(runtime.Version(), "go"), dir), nil
}
@@end
@@if need.notes

func notesFile() string {
	home, _ := os.UserHomeDir()
	return filepath.Join(home, ".@@{app.slug}-notes.txt")
}

func notes() []string {
	data, _ := os.ReadFile(notesFile())
	return strings.FieldsFunc(string(data), func(r rune) bool { return r == '\n' })
}
@@end
@@if use.note_add

func noteAdd(a map[string]string) (string, error) {
	text := strings.Join(strings.Fields(a["text"]), " ")
	if text == "" {
		return "", errors.New("The note is empty.")
	}
	f, err := os.OpenFile(notesFile(), os.O_APPEND|os.O_CREATE|os.O_WRONLY, 0o644)
	if err != nil {
		return "", err
	}
	_, err = f.WriteString(text + "\n")
	if e := f.Close(); err == nil {
		err = e
	}
	return fmt.Sprintf("Saved as note %d.", len(notes())), err
}
@@end
@@if use.note_list

func noteList(map[string]string) (string, error) {
	all := notes()
	if len(all) == 0 {
		return "No notes yet.", nil
	}
	for i := range all {
		all[i] = fmt.Sprintf("%d\t%s", i+1, all[i])
	}
	return strings.Join(all, "\n"), nil
}
@@end
@@if use.note_remove

func noteRemove(a map[string]string) (string, error) {
	all := notes()
	i, _ := strconv.Atoi(a["number"])
	if i < 1 || i > len(all) {
		return "", fmt.Errorf("There is no note %s.", a["number"])
	}
	gone, text := all[i-1], ""
	for k, n := range all {
		if k != i-1 {
			text += n + "\n"
		}
	}
	return "Removed: " + gone, os.WriteFile(notesFile(), []byte(text), 0o644)
}
@@end
@@for c in cmds
@@if c.custom

// @@{c.id|camel}: @@{c.help|comment}
func @@{c.id|camel}(a map[string]string) (string, error) {
	// Your code goes here. As a start it fills the text below with the values entered.
	out := "@@{c.template|json}"
@@for p in c.params
	out = strings.ReplaceAll(out, "{@@{p.name}}", a["@@{p.name}"])
@@end
	return out, nil
}
@@end
@@end

var commands = []command{
@@for c in cmds
@@if !c.params
	{id: "@@{c.id}", name: "@@{c.name}", title: "@@{c.title|json}", help: "@@{c.help|json}", run: @@{c.go_fn}},
@@else
	{id: "@@{c.id}", name: "@@{c.name}", title: "@@{c.title|json}", help: "@@{c.help|json}", run: @@{c.go_fn}, params: []param{
@@for p in c.params
		{"@@{p.name}", "@@{p.label|json}", "@@{p.type}", "@@{p.default|json}", strings.Split("@@{p.choice_list|json}", ",")},
@@end
	}},
@@end
@@end
}

// run calls a command by id or name. Missing values fall back to their defaults.
func run(id string, args map[string]string) (string, error) {
	for _, c := range commands {
		if c.id == id || c.name == id {
			values := map[string]string{}
			for _, p := range c.params {
				values[p.name] = p.def
				if v, ok := args[p.name]; ok {
					values[p.name] = v
				}
			}
			return c.run(values)
		}
	}
	return "", errors.New("Unknown command: " + id)
}
