package main

// Storage. The rest of the app only calls find, insert, update and remove.
@@if db.file
// Records live in one JSON file per collection inside data/. Writes are atomic.
@@else
// SQL is built from the schema table below; values always travel as parameters.
@@end

import (
@@if db.sql
	"database/sql"
@@else
	"encoding/json"
@@end
	"fmt"
@@if !db.server
	"os"
	"path/filepath"
@@end
	"strings"
@@if db.file
	"sync"
@@end
@@if db.sqlite

	_ "modernc.org/sqlite"
@@elif db.postgres

	_ "github.com/jackc/pgx/v5/stdlib"
@@elif db.my

	_ "github.com/go-sql-driver/mysql"
@@elif db.mssql

	_ "github.com/microsoft/go-mssqldb"
@@end
)

type field struct {
	name, kind string
	required   bool
}

// collection describes one kind of record and who may do what with it.
type collection struct {
	name, read, create, parent string
	fields                     []field
}

var schema = []collection{
@@for c in collections
	{name: "@@{c.name}", read: "@@{c.read}", create: "@@{c.create}", parent: "@@{c.parent}", fields: []field{
@@for f in c.fields
		{"@@{f.name}", "@@{f.type}", @@{?f.required:true}@@{?!f.required:false}},
@@end
	}},
@@end
}

func collectionByName(name string) *collection {
	for i := range schema {
		if schema[i].name == name {
			return &schema[i]
		}
	}
	return nil
}

type row = map[string]any

func text(v any) string {
	if v == nil {
		return ""
	}
	return fmt.Sprint(v)
}
@@if db.file

type store struct {
	mu   sync.Mutex
	dir  string
	data map[string][]row
}

func openStore() (*store, error) {
	dir := config("data_dir", filepath.Join(root, "data"))
	return &store{dir: dir, data: map[string][]row{}}, os.MkdirAll(dir, 0o755)
}

func (s *store) load(name string) []row {
	if _, ok := s.data[name]; !ok {
		var rows []row
		if data, err := os.ReadFile(filepath.Join(s.dir, name+".json")); err == nil {
			_ = json.Unmarshal(data, &rows)
		}
		s.data[name] = rows
	}
	return s.data[name]
}

func (s *store) save(name string) error {
	data, err := json.Marshal(s.data[name])
	if err != nil {
		return err
	}
	file := filepath.Join(s.dir, name+".json")
	if err := os.WriteFile(file+".tmp", data, 0o600); err != nil {
		return err
	}
	return os.Rename(file+".tmp", file)
}

// find returns the newest records first. where: exact matches; q: text any field may contain.
func (s *store) find(name string, where row, q string, limit, offset int) ([]row, int, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	items, total, q := []row{}, 0, strings.ToLower(q)
	rows := s.load(name)
	for i := len(rows) - 1; i >= 0; i-- {
		hit := true
		for k, v := range where {
			hit = hit && rows[i][k] == v
		}
		if q != "" && hit {
			hit = false
			for _, f := range collectionByName(name).fields {
				hit = hit || strings.Contains(strings.ToLower(text(rows[i][f.name])), q)
			}
		}
		if !hit {
			continue
		}
		if total >= offset && len(items) < limit {
			copied := row{}
			for k, v := range rows[i] {
				copied[k] = v
			}
			items = append(items, copied)
		}
		total++
	}
	return items, total, nil
}

func (s *store) insert(name string, r row) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	s.data[name] = append(s.load(name), r)
	return s.save(name)
}

func (s *store) update(name, id string, values row) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	for _, r := range s.load(name) {
		if r["id"] == id {
			for k, v := range values {
				r[k] = v
			}
		}
	}
	return s.save(name)
}

// remove deletes a record and everything that belongs to it.
func (s *store) remove(name, id string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	return s.removeLocked(name, id)
}

func (s *store) removeLocked(name, id string) error {
	for _, c := range schema {
		if c.parent == name {
			for _, r := range append([]row{}, s.load(c.name)...) {
				if r["parent_id"] == id {
					if err := s.removeLocked(c.name, text(r["id"])); err != nil {
						return err
					}
				}
			}
		}
	}
	kept := []row{}
	for _, r := range s.load(name) {
		if r["id"] != id {
			kept = append(kept, r)
		}
	}
	s.data[name] = kept
	return s.save(name)
}
@@else

type store struct{ db *sql.DB }

func columns(name string) []string {
@@if auth
	if name == "users" {
		return []string{"id", "name", "email", "password", "role", "created_at"}
	}
@@end
	cols := []string{"id", "parent_id", "user_id", "author", "created_at"}
	for _, f := range collectionByName(name).fields {
		cols = append(cols, f.name)
	}
	return cols
}

func openStore() (*store, error) {
@@if db.sqlite
	dir := config("data_dir", filepath.Join(root, "data"))
	if err := os.MkdirAll(dir, 0o755); err != nil {
		return nil, err
	}
	tables, err := os.ReadFile(filepath.Join(root, "database", "schema.sql"))
	if err != nil {
		return nil, err
	}
	db, err := sql.Open("sqlite", filepath.Join(dir, "app.db"))
	if err != nil {
		return nil, err
	}
	db.SetMaxOpenConns(1) // SQLite allows one writer at a time
	_, err = db.Exec(string(tables))
	return &store{db}, err
@@else
	host, port, name := config("db_host", "@@{db.host}"), config("db_port", "@@{db.port}"), config("db_name", "@@{db.database}")
	user, password := config("db_user", "@@{db.user}"), config("db_password", "")
@@if db.postgres
	quote := strings.NewReplacer(`\`, `\\`, `'`, `\'`).Replace
	db, err := sql.Open("pgx", fmt.Sprintf("host='%s' port='%s' dbname='%s' user='%s' password='%s'", quote(host), quote(port), quote(name), quote(user), quote(password)))
@@elif db.my
	db, err := sql.Open("mysql", fmt.Sprintf("%s:%s@tcp(%s:%s)/%s?charset=utf8mb4", user, password, host, port, name))
@@else
	db, err := sql.Open("sqlserver", fmt.Sprintf("server=%s;port=%s;database=%s;user id=%s;password=%s;TrustServerCertificate=true", host, port, name, user, password))
@@end
	if err == nil {
		err = db.Ping()
	}
	return &store{db}, err
@@end
}

// bind adapts ? placeholders to the database.
func bind(query string) string {
@@if db.postgres || db.mssql
	var b strings.Builder
	n := 0
	for _, c := range query {
		if c == '?' {
			n++
			fmt.Fprintf(&b, "@@{?db.postgres:$}@@{?db.mssql:@p}%d", n)
		} else {
			b.WriteRune(c)
		}
	}
	return b.String()
@@else
	return query
@@end
}

func arg(v any) any {
	if b, ok := v.(bool); ok {
		if b {
			return 1
		}
		return 0
	}
	return v
}

// find returns the newest records first. where: exact matches; q: text any field may contain.
func (s *store) find(name string, where row, q string, limit, offset int) ([]row, int, error) {
	var tests, words []string
	var args []any
	kinds := map[string]string{}
	for k, v := range where {
		tests, args = append(tests, k+" = ?"), append(args, arg(v))
	}
	if c := collectionByName(name); c != nil {
		for _, f := range c.fields {
			kinds[f.name] = f.kind
			if q != "" && f.kind != "number" && f.kind != "bool" {
				words, args = append(words, "LOWER("+f.name+") LIKE ?"), append(args, "%"+strings.ToLower(q)+"%")
			}
		}
	}
	if len(words) > 0 {
		tests = append(tests, "("+strings.Join(words, " OR ")+")")
	}
	cond, total, items := "", 0, []row{}
	if len(tests) > 0 {
		cond = " WHERE " + strings.Join(tests, " AND ")
	}
	if err := s.db.QueryRow(bind("SELECT COUNT(*) FROM "+name+cond), args...).Scan(&total); err != nil {
		return nil, 0, err
	}
@@if db.mssql
	page := fmt.Sprintf("OFFSET %d ROWS FETCH NEXT %d ROWS ONLY", offset, limit)
@@else
	page := fmt.Sprintf("LIMIT %d OFFSET %d", limit, offset)
@@end
	cols := columns(name)
	rows, err := s.db.Query(bind("SELECT "+strings.Join(cols, ", ")+" FROM "+name+cond+" ORDER BY created_at DESC, id DESC "+page), args...)
	if err != nil {
		return nil, 0, err
	}
	defer rows.Close()
	for rows.Next() {
		values, targets := make([]any, len(cols)), make([]any, len(cols))
		for i := range values {
			targets[i] = &values[i]
			if cols[i] == "created_at" {
				targets[i] = new(int64)
			} else if kinds[cols[i]] == "number" {
				targets[i] = new(sql.NullFloat64)
			} else if kinds[cols[i]] == "bool" {
				targets[i] = new(int)
			} else {
				targets[i] = new(sql.NullString)
			}
		}
		if err := rows.Scan(targets...); err != nil {
			return nil, 0, err
		}
		r := row{}
		for i, c := range cols {
			switch v := targets[i].(type) {
			case *int64:
				r[c] = *v
			case *int:
				r[c] = *v != 0
			case *sql.NullFloat64:
				r[c] = nil
				if v.Valid {
					r[c] = v.Float64
				}
			case *sql.NullString:
				r[c] = v.String
			}
		}
		items = append(items, r)
	}
	return items, total, rows.Err()
}

func (s *store) insert(name string, r row) error {
	cols := columns(name)
	args := make([]any, len(cols))
	for i, c := range cols {
		args[i] = arg(r[c])
	}
	_, err := s.db.Exec(bind("INSERT INTO "+name+" ("+strings.Join(cols, ", ")+") VALUES (?"+strings.Repeat(", ?", len(cols)-1)+")"), args...)
	return err
}

func (s *store) update(name, id string, values row) error {
	var sets []string
	var args []any
	for _, c := range columns(name) {
		if v, ok := values[c]; ok {
			sets, args = append(sets, c+" = ?"), append(args, arg(v))
		}
	}
	if len(sets) == 0 {
		return nil
	}
	_, err := s.db.Exec(bind("UPDATE "+name+" SET "+strings.Join(sets, ", ")+" WHERE id = ?"), append(args, id)...)
	return err
}

// remove deletes a record and everything that belongs to it.
func (s *store) remove(name, id string) error {
	for _, c := range schema {
		if c.parent == name {
			kids, _, err := s.find(c.name, row{"parent_id": id}, "", 100000, 0)
			if err != nil {
				return err
			}
			for _, k := range kids {
				if err := s.remove(c.name, text(k["id"])); err != nil {
					return err
				}
			}
		}
	}
	_, err := s.db.Exec(bind("DELETE FROM "+name+" WHERE id = ?"), id)
	return err
}
@@end
