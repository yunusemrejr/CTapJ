package main

// HTTP server: static files from public/ and a JSON API under /api/.
//
// GET    /api/health                      is the server up?
@@if auth
// GET    /api/me                          the signed-in user
// POST   /api/signup, /api/login, /api/logout
@@end
@@if data
// GET    /api/c/<collection>              list: ?q= &page= &size= &parent=
// POST   /api/c/<collection>              create
// GET    /api/c/<collection>/<id>         read   (PUT changes, DELETE deletes)
@@end
@@if tools
// POST   /api/tools/<ability>             run a function from core.go
@@end

import (
@@if auth
	"crypto/hmac"
	"crypto/pbkdf2"
@@end
@@if auth || data
	"crypto/rand"
@@end
@@if auth
	"crypto/sha256"
	"crypto/subtle"
@@end
@@if auth || data
	"encoding/hex"
@@end
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"log"
	"net"
	"net/http"
@@if data
	"net/url"
@@end
	"os"
@@if local
	"os/exec"
@@end
	"path"
	"path/filepath"
@@if local
	"runtime"
@@end
@@if auth || data
	"strconv"
@@end
	"strings"
@@if auth
	"sync"
@@end
	"time"
)

// problem is an error the visitor should see, with its HTTP status.
type problem struct {
	status  int
	message string
}

func (p problem) Error() string { return p.message }

type server struct {
	public string
@@if data

	store *store
@@end
@@if auth

	secret   []byte
	mu       sync.Mutex
	attempts map[string][]int64
@@end
}
@@if data

func newID() string {
	b := make([]byte, 12)
	_, _ = rand.Read(b)
	return hex.EncodeToString(b)
}

func one(rows []row, _ int, err error) (row, error) {
	if err != nil || len(rows) == 0 {
		return nil, err
	}
	return rows[0], nil
}
@@end
@@if auth

// ---- accounts ------------------------------------------------------------------------------

const week = 7 * 24 * 3600

// loadSecret returns the key that signs session cookies, created on first start.
func loadSecret() ([]byte, error) {
	dir := config("data_dir", filepath.Join(root, "data"))
	file := filepath.Join(dir, "secret.key")
	if data, err := os.ReadFile(file); err == nil {
		return data, nil
	}
	b := make([]byte, 32)
	_, _ = rand.Read(b)
	key := []byte(hex.EncodeToString(b))
	if err := os.MkdirAll(dir, 0o755); err != nil {
		return nil, err
	}
	return key, os.WriteFile(file, key, 0o600)
}

func hashPassword(password string, salt []byte) string {
	if salt == nil {
		salt = make([]byte, 16)
		_, _ = rand.Read(salt)
	}
	key, err := pbkdf2.Key(sha256.New, password, salt, 600_000, 32)
	if err != nil {
		panic(err)
	}
	return hex.EncodeToString(salt) + "$" + hex.EncodeToString(key)
}

func (s *server) sign(body string) string {
	m := hmac.New(sha256.New, s.secret)
	m.Write([]byte(body))
	return hex.EncodeToString(m.Sum(nil))
}

func (s *server) makeToken(id string) string {
	body := fmt.Sprintf("%s.%d", id, time.Now().Unix()+week)
	return body + "." + s.sign(body)
}

func (s *server) userOf(r *http.Request) (row, error) {
	c, err := r.Cookie("sid")
	if err != nil {
		return nil, nil
	}
	parts := strings.Split(c.Value, ".")
	if len(parts) != 3 || !hmac.Equal([]byte(s.sign(parts[0]+"."+parts[1])), []byte(parts[2])) {
		return nil, nil
	}
	if until, _ := strconv.ParseInt(parts[1], 10, 64); until < time.Now().Unix() {
		return nil, nil
	}
	return one(s.store.find("users", row{"id": parts[0]}, "", 1, 0))
}

func publicUser(u row) any {
	if u == nil {
		return nil
	}
	return row{"id": u["id"], "name": u["name"], "email": u["email"], "role": u["role"]}
}

func (s *server) signup(v row) (row, error) {
	name, email, password := strings.TrimSpace(text(v["name"])), strings.ToLower(strings.TrimSpace(text(v["email"]))), text(v["password"])
	if name == "" || len(name) > 80 || len(email) > 200 || !strings.Contains(email, "@") {
		return nil, problem{400, "Enter your name and a valid email address."}
	}
	if len(password) < 8 {
		return nil, problem{400, "Use a password with at least 8 characters."}
	}
	hash := hashPassword(password, nil)
	s.mu.Lock()
	defer s.mu.Unlock()
	if u, err := one(s.store.find("users", row{"email": email}, "", 1, 0)); err != nil {
		return nil, err
	} else if u != nil {
		return nil, problem{409, "This email address is already registered."}
	}
	_, total, err := s.store.find("users", row{}, "", 1, 0)
	if err != nil {
		return nil, err
	}
	role := "user"
	if total == 0 {
		role = "admin" // the first account runs the site
	}
	user := row{"id": newID(), "name": name, "email": email, "password": hash, "role": role, "created_at": time.Now().Unix()}
	return user, s.store.insert("users", user)
}

func (s *server) login(v row, address string) (row, error) {
	now := time.Now().Unix()
	s.mu.Lock()
	recent := []int64{}
	for _, t := range s.attempts[address] {
		if t > now-900 {
			recent = append(recent, t)
		}
	}
	s.attempts[address] = recent
	s.mu.Unlock()
	if len(recent) >= 10 {
		return nil, problem{429, "Too many attempts. Try again in a few minutes."}
	}
	user, err := one(s.store.find("users", row{"email": strings.ToLower(strings.TrimSpace(text(v["email"])))}, "", 1, 0))
	if err != nil {
		return nil, err
	}
	stored := "00$00" // unknown accounts take just as long to answer
	if user != nil {
		stored = text(user["password"])
	}
	salt, _ := hex.DecodeString(strings.Split(stored, "$")[0])
	if subtle.ConstantTimeCompare([]byte(hashPassword(text(v["password"]), salt)), []byte(stored)) != 1 {
		s.mu.Lock()
		s.attempts[address] = append(s.attempts[address], now)
		s.mu.Unlock()
		return nil, problem{401, "Email or password is not correct."}
	}
	return user, nil
}
@@end
@@if data

// ---- records -----------------------------------------------------------------------------------

func allowed(rule string, user, record row) bool {
	if rule == "public" || user != nil && user["role"] == "admin" {
		return true
	}
	if rule == "owner" {
		return user != nil && (record == nil || record["user_id"] == user["id"])
	}
	return rule == "user" && user != nil
}

func denied(user row, message string) error {
	if user == nil {
		return problem{401, message}
	}
	return problem{403, message}
}

// fetch returns a record the user may read; a child is only as visible as its parent.
func (s *server) fetch(c *collection, id string, user row) (row, error) {
	r, err := one(s.store.find(c.name, row{"id": id}, "", 1, 0))
	if err != nil {
		return nil, err
	}
	if r == nil || !allowed(c.read, user, r) {
		return nil, problem{404, "This record does not exist or is private."}
	}
	if parent := text(r["parent_id"]); c.parent != "" && parent != "" {
		if _, err := s.fetch(collectionByName(c.parent), parent, user); err != nil {
			return nil, err
		}
	}
	return r, nil
}

// clean keeps known fields only, checks required ones and converts types.
func clean(c *collection, v row) (row, error) {
	out := row{}
	for _, f := range c.fields {
		value, label := v[f.name], strings.ReplaceAll(f.name, "_", " ")
		if f.kind == "bool" {
			out[f.name] = value == true || value == 1.0 || value == "true" || value == "yes" || value == "1"
			continue
		}
		s := text(value)
		if strings.TrimSpace(s) == "" {
			if f.required {
				return nil, problem{400, "Fill in: " + label + "."}
			}
			out[f.name] = ""
			if f.kind == "number" {
				out[f.name] = nil
			}
			continue
		}
		if f.kind == "number" {
			n, err := strconv.ParseFloat(strings.TrimSpace(s), 64)
			if err != nil {
				return nil, problem{400, "This must be a number: " + label + "."}
			}
			out[f.name] = n
			continue
		}
		most := 500
		if f.kind == "long" {
			most = 100_000
		}
		if r := []rune(s); len(r) > most {
			s = string(r[:most])
		}
		if f.kind == "email" && !strings.Contains(s, "@") {
			return nil, problem{400, "Enter a valid email address."}
		}
		out[f.name] = s
	}
	return out, nil
}

func (s *server) records(method, name, id string, q url.Values, v, user row) (row, error) {
	c := collectionByName(name)
	if c == nil {
		return nil, problem{404, "Unknown collection."}
	}
	if id == "" && method == "GET" {
		where, parent := row{}, q.Get("parent")
		if !allowed(c.read, user, nil) {
			return nil, denied(user, "Log in with an account that may see this.")
		}
		if c.read == "owner" && user["role"] != "admin" {
			where["user_id"] = user["id"]
		}
		if parent != "" {
			where["parent_id"] = parent
			if c.parent != "" {
				if _, err := s.fetch(collectionByName(c.parent), parent, user); err != nil {
					return nil, err
				}
			}
		} else if c.parent != "" && collectionByName(c.parent).read != "public" && (user == nil || user["role"] != "admin") {
			return nil, problem{400, "Name the parent record."}
		}
		size, err := strconv.Atoi(q.Get("size"))
		if err != nil {
			size = 20
		}
		page, _ := strconv.Atoi(q.Get("page"))
		size, page = min(100, max(1, size)), max(1, page)
		items, total, err := s.store.find(c.name, where, q.Get("q"), size, (page-1)*size)
		return row{"items": items, "total": total, "page": page, "size": size}, err
	}
	if id == "" && method == "POST" {
		if !allowed(c.create, user, nil) {
			return nil, denied(user, "Log in with an account that may add this.")
		}
		record, err := clean(c, v)
		if err != nil {
			return nil, err
		}
		record["parent_id"] = ""
		if c.parent != "" {
			record["parent_id"] = text(v["parent_id"])
			if _, err := s.fetch(collectionByName(c.parent), text(v["parent_id"]), user); err != nil {
				return nil, err
			}
		}
		record["id"], record["created_at"], record["user_id"], record["author"] = newID(), time.Now().Unix(), "", ""
		if user != nil {
			record["user_id"], record["author"] = user["id"], user["name"]
		}
		return record, s.store.insert(c.name, record)
	}
	record, err := s.fetch(c, id, user)
	if err != nil || method == "GET" {
		return record, err
	}
@@if auth
	if user == nil || user["role"] != "admin" && (text(record["user_id"]) == "" || record["user_id"] != user["id"]) {
		return nil, denied(user, "Only the author or an administrator can change this.")
	}
@@elif !local
	if method != "GET" {
		return nil, problem{403, "Records cannot be changed here: this site has no accounts."}
	}
@@end
	switch method {
	case "PUT":
		merged := row{}
		for _, m := range []row{record, v} {
			for k, x := range m {
				merged[k] = x
			}
		}
		values, err := clean(c, merged)
		if err != nil {
			return nil, err
		}
		for k, x := range values {
			record[k] = x
		}
		return record, s.store.update(c.name, id, values)
	case "DELETE":
		return row{"ok": true}, s.store.remove(c.name, id)
	}
	return nil, problem{405, "Method not allowed."}
}
@@end

// ---- HTTP ------------------------------------------------------------------------------------------

func writeJSON(w http.ResponseWriter, status int, data any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(status)
	e := json.NewEncoder(w)
	e.SetEscapeHTML(false)
	_ = e.Encode(data)
}

func readBody(w http.ResponseWriter, r *http.Request) (map[string]any, error) {
	// Browsers cannot send this type across sites without asking first: it stops CSRF.
	if !strings.HasPrefix(r.Header.Get("Content-Type"), "application/json") {
		return nil, problem{415, "Send JSON."}
	}
	data, err := io.ReadAll(http.MaxBytesReader(w, r.Body, 2_000_000))
	if err != nil {
		return nil, problem{413, "This is too large."}
	}
	body := map[string]any{}
	if len(data) > 0 && json.Unmarshal(data, &body) != nil {
		return nil, problem{400, "The JSON is not valid."}
	}
	return body, nil
}

func (s *server) api(w http.ResponseWriter, r *http.Request) error {
	parts := append(strings.Split(strings.TrimPrefix(r.URL.Path, "/api/"), "/"), "", "")
	area, method := parts[0], r.Method
	if method == "HEAD" {
		method = "GET"
	}
@@if auth || data || tools
	body := map[string]any{}
	if method != "GET" {
		var err error
		if body, err = readBody(w, r); err != nil {
			return err
		}
	}
@@else
	if method != "GET" {
		if _, err := readBody(w, r); err != nil {
			return err
		}
	}
@@end
@@if auth
	user, err := s.userOf(r)
	if err != nil {
		return err
	}
	cookie := http.Cookie{Name: "sid", Path: "/", HttpOnly: true, SameSite: http.SameSiteLaxMode, Secure: config("cookie_secure", "") == "true"}
@@elif data
	var user row
@@end
	switch {
	case area == "health":
		writeJSON(w, 200, map[string]any{"ok": true, "name": appName, "version": appVersion})
@@if auth
	case area == "me":
		writeJSON(w, 200, row{"user": publicUser(user)})
	case (area == "signup" || area == "login") && method == "POST":
		var u row
		if area == "signup" {
			u, err = s.signup(body)
		} else {
			host, _, _ := net.SplitHostPort(r.RemoteAddr)
			u, err = s.login(body, host)
		}
		if err != nil {
			return err
		}
		cookie.Value, cookie.MaxAge = s.makeToken(text(u["id"])), week
		http.SetCookie(w, &cookie)
		writeJSON(w, 200, row{"user": publicUser(u)})
	case area == "logout" && method == "POST":
		cookie.MaxAge = -1
		http.SetCookie(w, &cookie)
		writeJSON(w, 200, row{"ok": true})
@@end
@@if data
	case area == "c":
		out, err := s.records(method, parts[1], parts[2], r.URL.Query(), body, user)
		if err != nil {
			return err
		}
		status := 200
		if method == "POST" {
			status = 201
		}
		writeJSON(w, status, out)
@@end
@@if tools
	case area == "tools" && method == "POST":
		args := map[string]string{}
		for k, v := range body {
			args[k] = fmt.Sprint(v)
		}
		out, err := run(parts[1], args)
		if err != nil {
			return problem{400, err.Error()}
		}
		writeJSON(w, 200, map[string]any{"output": out})
@@end
	default:
		return problem{404, "Not found."}
	}
	return nil
}

var types = map[string]string{".html": "text/html; charset=utf-8", ".css": "text/css; charset=utf-8", ".js": "text/javascript; charset=utf-8", ".webmanifest": "application/manifest+json"}

func (s *server) static(w http.ResponseWriter, r *http.Request) {
	name := path.Clean("/" + r.URL.Path)
	if name == "/" {
		name = "/index.html"
	} else if path.Ext(name) == "" {
		name += ".html"
	}
	status, file := 200, filepath.Join(s.public, filepath.FromSlash(name))
	data, err := os.ReadFile(file)
	if err != nil {
		status, file = 404, filepath.Join(s.public, "404.html")
		data, _ = os.ReadFile(file)
	}
	kind := types[strings.ToLower(filepath.Ext(file))]
	if kind == "" {
		kind = http.DetectContentType(data)
	}
	w.Header().Set("Content-Type", kind)
	w.Header().Set("Cache-Control", "no-cache")
	w.WriteHeader(status)
	if r.Method != "HEAD" {
		_, _ = w.Write(data)
	}
}

func (s *server) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	h := w.Header()
	h.Set("X-Content-Type-Options", "nosniff")
	h.Set("Referrer-Policy", "same-origin")
	h.Set("X-Frame-Options", "SAMEORIGIN")
	h.Set("Content-Security-Policy", "default-src 'self'; img-src 'self' data: https:; style-src 'self' 'unsafe-inline' https://fonts.googleapis.com; font-src 'self' https://fonts.gstatic.com")
	err := func() error {
@@if local
		// Only this computer may talk to the app, whatever name it was reached by.
		if host, _, _ := strings.Cut(r.Host, ":"); host != "127.0.0.1" && host != "localhost" {
			return problem{403, "This app only answers on this computer."}
		}
@@end
		if strings.Contains(r.URL.Path, "..") || strings.ContainsAny(r.URL.Path, "\x00\\") {
			return problem{400, "Bad address."}
		}
		if strings.HasPrefix(r.URL.Path, "/api/") {
			return s.api(w, r)
		}
		if r.Method != "GET" && r.Method != "HEAD" {
			return problem{405, "Method not allowed."}
		}
		s.static(w, r)
		return nil
	}()
	var p problem
	if errors.As(err, &p) {
		writeJSON(w, p.status, map[string]any{"error": p.message})
	} else if err != nil {
		log.Printf("error: %s %s: %v", r.Method, r.URL.Path, err)
		writeJSON(w, 500, map[string]any{"error": "Something went wrong on the server."})
	}
	if config("log", "") == "true" {
		log.Println(r.Method, r.URL.Path)
	}
}

func serve() int {
	log.SetFlags(log.Ltime)
	host, port := config("host", "127.0.0.1"), config("port", "@@{port}")
	s := &server{public: filepath.Join(root, "public")@@{?auth:, attempts: map[string][]int64{}}}
@@if data
	var err error
	if s.store, err = openStore(); err != nil {
		log.Println("The storage could not be opened:", err)
		return 1
	}
@@end
@@if auth
	if s.secret, err = loadSecret(); err != nil {
		log.Println(err)
		return 1
	}
@@end
	l, errListen := net.Listen("tcp", net.JoinHostPort(host, port))
	if errListen != nil {
		log.Printf("Cannot use port %s: %v. Change it in @@{cfg.file}.", port, errListen)
		return 1
	}
	if host == "0.0.0.0" {
		host = "127.0.0.1"
	}
	address := "http://" + net.JoinHostPort(host, port)
	fmt.Printf("%s is running at %s  (stop with Ctrl+C)\n", appName, address)
@@if local
	if config("open_window", "true") == "true" {
		open := map[string][]string{"darwin": {"open"}, "windows": {"rundll32", "url.dll,FileProtocolHandler"}}[runtime.GOOS]
		if open == nil {
			open = []string{"xdg-open"}
		}
		_ = exec.Command(open[0], append(open[1:], address)...).Start()
	}
@@end
	web := http.Server{Handler: s, ReadHeaderTimeout: 10 * time.Second, ReadTimeout: 60 * time.Second, IdleTimeout: 2 * time.Minute}
	log.Println(web.Serve(l))
	return 1
}
