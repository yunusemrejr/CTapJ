"""Storage. The rest of the app only calls the five functions of Store.

@@if db.file
Records live in one JSON file per collection inside data/. Writes are atomic.
@@else
SQL is built from the SCHEMA table below; values always travel as parameters.
@@end
"""
@@if db.file
import json
import os
@@end
@@if db.sqlite
import sqlite3
@@elif db.postgres
import psycopg
@@elif db.my
import pymysql
@@elif db.mssql
import pymssql
@@end
import threading

from . import config

# Collections: fields as (name, type, required), access rules and the parent collection.
SCHEMA = {
@@for c in collections
    "@@{c.name}": {"read": "@@{c.read}", "create": "@@{c.create}", "parent": "@@{c.parent}", "fields": [
@@for f in c.fields
        ("@@{f.name}", "@@{f.type}", @@{?f.required:True}@@{?!f.required:False}),
@@end
    ]},
@@end
}
BASE = ["id", "parent_id", "user_id", "author", "created_at"]
@@if auth
USERS = ["id", "name", "email", "password", "role", "created_at"]
@@end


def columns(name: str) -> list[str]:
@@if auth
    if name == "users":
        return USERS
@@end
    return BASE + [f[0] for f in SCHEMA[name]["fields"]]
@@if db.file


class Store:
    def __init__(self) -> None:
        self.lock, self.data = threading.RLock(), {}
        config.DATA.mkdir(parents=True, exist_ok=True)

    def _load(self, name: str) -> list[dict]:
        if name not in self.data:
            path = config.DATA / f"{name}.json"
            self.data[name] = json.loads(path.read_text(encoding="utf-8")) if path.exists() else []
        return self.data[name]

    def _save(self, name: str) -> None:
        path = config.DATA / f"{name}.json"
        tmp = path.with_suffix(".tmp")
        tmp.write_text(json.dumps(self.data[name], ensure_ascii=False), encoding="utf-8")
        os.replace(tmp, path)

    def find(self, name: str, where: dict, q: str = "", limit: int = 1, offset: int = 0) -> tuple[list[dict], int]:
        """Newest first. where: exact matches; q: text that any field may contain."""
        with self.lock:
            hits = [r for r in reversed(self._load(name)) if all(r.get(k) == v for k, v in where.items())]
            if q:
                hits = [r for r in hits if any(q.lower() in str(r[f[0]]).lower() for f in SCHEMA[name]["fields"] if r.get(f[0]) is not None)]
            return [dict(r) for r in hits[offset:offset + limit]], len(hits)

    def insert(self, name: str, record: dict) -> None:
        with self.lock:
            self._load(name).append(record)
            self._save(name)

    def update(self, name: str, id: str, values: dict) -> None:
        with self.lock:
            for r in self._load(name):
                if r["id"] == id:
                    r.update(values)
            self._save(name)

    def delete(self, name: str, id: str) -> None:
        """Deletes a record and everything that belongs to it."""
        with self.lock:
            for child, spec in SCHEMA.items():
                if spec["parent"] == name:
                    for r in [r for r in self._load(child) if r["parent_id"] == id]:
                        self.delete(child, r["id"])
            self.data[name] = [r for r in self._load(name) if r["id"] != id]
            self._save(name)
@@else

MARK = "@@{?db.sqlite:?}@@{?!db.sqlite:%s}"


class Store:
    def __init__(self) -> None:
        self.lock = threading.RLock()
        self.db = None
        self._run(None)

    def _connect(self):
@@if db.sqlite
        config.DATA.mkdir(parents=True, exist_ok=True)
        db = sqlite3.connect(config.DATA / "app.db", check_same_thread=False)
        db.executescript((config.ROOT / "database" / "schema.sql").read_text(encoding="utf-8"))
        return db
@@else
        host, port, name = config.get("db_host", "@@{db.host}"), int(config.get("db_port", "@@{db.port}")), config.get("db_name", "@@{db.database}")
        user, password = config.get("db_user", "@@{db.user}"), config.get("db_password")
@@if db.postgres
        return psycopg.connect(host=host, port=port, dbname=name, user=user, password=password)
@@elif db.my
        return pymysql.connect(host=host, port=port, database=name, user=user, password=password, charset="utf8mb4")
@@elif db.mssql
        return pymssql.connect(server=host, port=str(port), database=name, user=user, password=password)
@@end
@@end

    def _run(self, sql: str | None, args: list = ()) -> list[tuple]:
        """Runs one statement in its own transaction and reconnects once when the link was lost."""
        with self.lock:
            for attempt in (1, 2):
                try:
                    self.db = self.db or self._connect()
                    if sql is None:
                        return []
                    cur = self.db.cursor()
                    cur.execute(sql, tuple(args))
                    rows = cur.fetchall() if cur.description else []
                    self.db.commit()
                    return rows
                except Exception:
                    try:
                        self.db and self.db.close()
                    except Exception:
                        pass
                    self.db = None
                    if attempt == 2:
                        raise
        return []

    def find(self, name: str, where: dict, q: str = "", limit: int = 1, offset: int = 0) -> tuple[list[dict], int]:
        """Newest first. where: exact matches; q: text that any field may contain."""
        cols, tests, args = columns(name), [f"{k} = {MARK}" for k in where], list(where.values())
        text = [f[0] for f in SCHEMA.get(name, {"fields": []})["fields"] if f[1] not in ("number", "bool")]
        if q and text:
            tests.append("(" + " OR ".join(f"LOWER({c}) LIKE {MARK}" for c in text) + ")")
            args += ["%" + q.lower() + "%"] * len(text)
        cond = " WHERE " + " AND ".join(tests) if tests else ""
        total = self._run(f"SELECT COUNT(*) FROM {name}{cond}", args)[0][0]
@@if db.mssql
        page = f"OFFSET {int(offset)} ROWS FETCH NEXT {int(limit)} ROWS ONLY"
@@else
        page = f"LIMIT {int(limit)} OFFSET {int(offset)}"
@@end
        rows = self._run(f"SELECT {', '.join(cols)} FROM {name}{cond} ORDER BY created_at DESC, id DESC {page}", args)
        kinds = {f[0]: f[1] for f in SCHEMA.get(name, {"fields": []})["fields"]}
        return [{c: bool(v) if kinds.get(c) == "bool" else v for c, v in zip(cols, r)} for r in rows], total

    def insert(self, name: str, record: dict) -> None:
        cols = columns(name)
        self._run(f"INSERT INTO {name} ({', '.join(cols)}) VALUES ({', '.join([MARK] * len(cols))})", [_sql(record.get(c)) for c in cols])

    def update(self, name: str, id: str, values: dict) -> None:
        keys = [k for k in values if k in columns(name)]
        if keys:
            self._run(f"UPDATE {name} SET {', '.join(f'{k} = {MARK}' for k in keys)} WHERE id = {MARK}", [*(_sql(values[k]) for k in keys), id])

    def delete(self, name: str, id: str) -> None:
        """Deletes a record and everything that belongs to it."""
        for child, spec in SCHEMA.items():
            if spec["parent"] == name:
                for r in self.find(child, {"parent_id": id}, limit=100000)[0]:
                    self.delete(child, r["id"])
        self._run(f"DELETE FROM {name} WHERE id = {MARK}", [id])


def _sql(value):
    return int(value) if isinstance(value, bool) else value
@@end
