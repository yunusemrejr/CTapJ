//! Storage. The rest of the app only calls the methods of `Store`.
@@if db.file
//! Records live in one JSON file per collection inside data/. Writes are atomic.
@@else
//! SQL is built from the SCHEMA table below; values always travel as parameters.
@@end

use crate::config;
@@if db.file
use crate::json;
@@end
use crate::json::Value;

pub struct Field {
    pub name: &'static str,
    pub kind: &'static str,
    pub required: bool,
}

/// One kind of record and who may do what with it.
pub struct Collection {
    pub name: &'static str,
    pub read: &'static str,
    pub create: &'static str,
    pub parent: &'static str,
    pub fields: &'static [Field],
}

pub const SCHEMA: &[Collection] = &[
@@for c in collections
    Collection {
        name: "@@{c.name}",
        read: "@@{c.read}",
        create: "@@{c.create}",
        parent: "@@{c.parent}",
        fields: &[
@@for f in c.fields
            Field { name: "@@{f.name}", kind: "@@{f.type}", required: @@{?f.required:true}@@{?!f.required:false} },
@@end
        ],
    },
@@end
];

pub fn collection(name: &str) -> Option<&'static Collection> {
    SCHEMA.iter().find(|c| c.name == name)
}

pub type Found = (Vec<Value>, usize);
@@if db.file

#[derive(Default)]
pub struct Store {
    data: std::collections::HashMap<String, Vec<Value>>,
}

impl Store {
    pub fn open() -> Result<Self, String> {
        std::fs::create_dir_all(config::data()).map_err(|e| e.to_string())?;
        Ok(Self::default())
    }

    fn rows(&mut self, name: &str) -> &mut Vec<Value> {
        self.data.entry(name.into()).or_insert_with(|| {
            let text = std::fs::read_to_string(config::data().join(format!("{name}.json"))).unwrap_or_default();
            match json::parse(&text) {
                Ok(Value::Arr(rows)) => rows,
                _ => Vec::new(),
            }
        })
    }

    fn save(&mut self, name: &str) -> Result<(), String> {
        let text = Value::Arr(self.rows(name).clone()).write("");
        let (file, tmp) = (config::data().join(format!("{name}.json")), config::data().join(format!("{name}.tmp")));
        std::fs::write(&tmp, text).and_then(|()| std::fs::rename(&tmp, &file)).map_err(|e| e.to_string())
    }

    /// Newest first. `filter`: exact matches; `q`: text that any field may contain.
    pub fn find(&mut self, name: &str, filter: &[(&str, &str)], q: &str, limit: usize, offset: usize) -> Result<Found, String> {
        let (q, fields) = (q.to_lowercase(), collection(name).map_or(&[] as &[Field], |c| c.fields));
        let hits: Vec<&Value> = self.rows(name).iter().rev().filter(|r| filter.iter().all(|(k, v)| r.text(k) == *v) && (q.is_empty() || fields.iter().any(|f| r.text(f.name).to_lowercase().contains(&q)))).collect();
        Ok((hits.iter().skip(offset).take(limit).map(|v| (*v).clone()).collect(), hits.len()))
    }

    pub fn insert(&mut self, name: &str, record: &Value) -> Result<(), String> {
        self.rows(name).push(record.clone());
        self.save(name)
    }

    pub fn update(&mut self, name: &str, id: &str, values: &[(String, Value)]) -> Result<(), String> {
        for r in self.rows(name).iter_mut().filter(|r| r.text("id") == id) {
            for (k, v) in values {
                r.set(k, v.clone());
            }
        }
        self.save(name)
    }

    /// Deletes a record and everything that belongs to it.
    pub fn delete(&mut self, name: &str, id: &str) -> Result<(), String> {
        for c in SCHEMA.iter().filter(|c| c.parent == name) {
            let children: Vec<String> = self.rows(c.name).iter().filter(|r| r.text("parent_id") == id).map(|r| r.text("id")).collect();
            for child in children {
                self.delete(c.name, &child)?;
            }
        }
        self.rows(name).retain(|r| r.text("id") != id);
        self.save(name)
    }
}
@@else

fn columns(name: &str) -> Vec<&'static str> {
@@if auth
    if name == "users" {
        return vec!["id", "name", "email", "password", "role", "created_at"];
    }
@@end
    let mut cols = vec!["id", "parent_id", "user_id", "author", "created_at"];
    cols.extend(collection(name).into_iter().flat_map(|c| c.fields).map(|f| f.name));
    cols
}

/// How a column travels: as text, whole number ("int"), decimal ("number") or "bool".
fn kind_of(name: &str, column: &str) -> &'static str {
    if column == "created_at" {
        return "int";
    }
    collection(name).and_then(|c| c.fields.iter().find(|f| f.name == column)).map_or("text", |f| if f.kind == "number" || f.kind == "bool" { f.kind } else { "text" })
}

/// One value on its way to the database.
enum Arg {
    Text(String),
    Int(i64),
    Bool(i16),
    Number(Option<f64>),
}

fn arg(kind: &str, v: &Value) -> Arg {
    match (kind, v) {
        ("int", v) => Arg::Int(v.write("").parse().unwrap_or(0)),
        ("bool", v) => Arg::Bool(i16::from(*v == Value::Bool(true))),
        ("number", v) => Arg::Number(v.write("").parse().ok()),
        (_, Value::Str(s)) => Arg::Text(s.clone()),
        _ => Arg::Text(String::new()),
    }
}

fn number(n: Option<f64>) -> Value {
    n.map_or(Value::Null, |n| Value::Num(n.to_string()))
}

pub struct Store {
@@if db.sqlite
    db: rusqlite::Connection,
@@elif db.postgres
    db: Option<postgres::Client>,
@@elif db.my
    db: mysql::Pool,
@@else
    db: Option<tiberius::Client<tokio_util::compat::Compat<tokio::net::TcpStream>>>,
    runtime: tokio::runtime::Runtime,
@@end
}

impl Store {
@@if db.sqlite
    pub fn open() -> Result<Self, String> {
        let text = |e: rusqlite::Error| e.to_string();
        std::fs::create_dir_all(config::data()).map_err(|e| e.to_string())?;
        let db = rusqlite::Connection::open(config::data().join("app.db")).map_err(text)?;
        let tables = std::fs::read_to_string(config::root().join("database/schema.sql")).map_err(|e| e.to_string())?;
        db.execute_batch(&tables).map_err(text)?;
        Ok(Self { db })
    }

    fn query(&mut self, sql: &str, args: Vec<Arg>, kinds: &[&str]) -> Result<Vec<Vec<Value>>, String> {
        use rusqlite::types::Value as Sql;
        let args = args.into_iter().map(|a| match a {
            Arg::Text(s) => Sql::Text(s),
            Arg::Int(n) => Sql::Integer(n),
            Arg::Bool(b) => Sql::Integer(b.into()),
            Arg::Number(n) => n.map_or(Sql::Null, Sql::Real),
        });
        let mut statement = self.db.prepare(sql).map_err(|e| e.to_string())?;
        let mut rows = statement.query(rusqlite::params_from_iter(args)).map_err(|e| e.to_string())?;
        let mut out = Vec::new();
        while let Some(r) = rows.next().map_err(|e| e.to_string())? {
            let cell = |(i, kind): (usize, &&str)| -> rusqlite::Result<Value> {
                Ok(match *kind {
                    "int" => Value::Num(r.get::<_, i64>(i)?.to_string()),
                    "bool" => Value::Bool(r.get::<_, Option<i64>>(i)?.unwrap_or(0) != 0),
                    "number" => number(r.get(i)?),
                    _ => Value::Str(r.get::<_, Option<String>>(i)?.unwrap_or_default()),
                })
            };
            out.push(kinds.iter().enumerate().map(cell).collect::<Result<Vec<_>, _>>().map_err(|e| e.to_string())?);
        }
        Ok(out)
    }
@@elif db.postgres
    pub fn open() -> Result<Self, String> {
        let mut store = Self { db: None };
        store.query("SELECT 1", Vec::new(), &[]).map(|_| store)
    }

    fn connect() -> Result<postgres::Client, postgres::Error> {
        postgres::Config::new()
            .host(&config::get("db_host", "@@{db.host}"))
            .port(config::get("db_port", "@@{db.port}").parse().unwrap_or(5432))
            .dbname(&config::get("db_name", "@@{db.database}"))
            .user(&config::get("db_user", "@@{db.user}"))
            .password(config::get("db_password", ""))
            .connect(postgres::NoTls)
    }

    fn query(&mut self, sql: &str, args: Vec<Arg>, kinds: &[&str]) -> Result<Vec<Vec<Value>>, String> {
        use postgres::types::ToSql;
        let args: Vec<Box<dyn ToSql + Sync>> = args.into_iter().map(|a| -> Box<dyn ToSql + Sync> { match a { Arg::Text(s) => Box::new(s), Arg::Int(n) => Box::new(n), Arg::Bool(b) => Box::new(b), Arg::Number(n) => Box::new(n) } }).collect();
        let refs: Vec<&(dyn ToSql + Sync)> = args.iter().map(|a| &**a).collect();
        if self.db.as_ref().is_none_or(postgres::Client::is_closed) {
            self.db = Some(Self::connect().map_err(|e| e.to_string())?);
        }
        let mut sql = sql.to_string();
        for n in 1..=refs.len() {
            sql = sql.replacen('?', &format!("${n}"), 1); // PostgreSQL numbers its placeholders
        }
        let Some(db) = self.db.as_mut() else { return Err("not connected".into()) };
        let rows = db.query(sql.as_str(), &refs).map_err(|e| e.to_string())?;
        Ok(rows.iter().map(|r| kinds.iter().enumerate().map(|(i, kind)| match *kind {
            "int" => Value::Num(r.get::<_, i64>(i).to_string()),
            "bool" => Value::Bool(r.get::<_, Option<i16>>(i).unwrap_or(0) != 0),
            "number" => number(r.get(i)),
            _ => Value::Str(r.get::<_, Option<String>>(i).unwrap_or_default()),
        }).collect()).collect())
    }
@@elif db.my
    pub fn open() -> Result<Self, String> {
        let options = mysql::OptsBuilder::new()
            .ip_or_hostname(Some(config::get("db_host", "@@{db.host}")))
            .tcp_port(config::get("db_port", "@@{db.port}").parse().unwrap_or(3306))
            .db_name(Some(config::get("db_name", "@@{db.database}")))
            .user(Some(config::get("db_user", "@@{db.user}")))
            .pass(Some(config::get("db_password", "")));
        Ok(Self { db: mysql::Pool::new(options).map_err(|e| e.to_string())? })
    }

    fn query(&mut self, sql: &str, args: Vec<Arg>, kinds: &[&str]) -> Result<Vec<Vec<Value>>, String> {
        use mysql::prelude::Queryable;
        let args: Vec<mysql::Value> = args.into_iter().map(|a| match a { Arg::Text(s) => s.into(), Arg::Int(n) => n.into(), Arg::Bool(b) => b.into(), Arg::Number(n) => n.into() }).collect();
        let mut db = self.db.get_conn().map_err(|e| e.to_string())?;
        let rows: Vec<mysql::Row> = db.exec(sql, mysql::Params::Positional(args)).map_err(|e| e.to_string())?;
        Ok(rows.iter().map(|r| kinds.iter().enumerate().map(|(i, kind)| match *kind {
            "int" => Value::Num(r.get::<i64, _>(i).unwrap_or(0).to_string()),
            "bool" => Value::Bool(r.get::<Option<i64>, _>(i).flatten().unwrap_or(0) != 0),
            "number" => number(r.get::<Option<f64>, _>(i).flatten()),
            _ => Value::Str(r.get::<Option<String>, _>(i).flatten().unwrap_or_default()),
        }).collect()).collect())
    }
@@else
    pub fn open() -> Result<Self, String> {
        let runtime = tokio::runtime::Builder::new_current_thread().enable_all().build().map_err(|e| e.to_string())?;
        let mut store = Self { db: None, runtime };
        store.query("SELECT 1", Vec::new(), &[]).map(|_| store)
    }

    fn query(&mut self, sql: &str, args: Vec<Arg>, kinds: &[&str]) -> Result<Vec<Vec<Value>>, String> {
        use tokio_util::compat::TokioAsyncWriteCompatExt;
        let mut sql = sql.to_string();
        for n in 1..=args.len() {
            sql = sql.replacen('?', &format!("@P{n}"), 1); // SQL Server names its placeholders
        }
        let slot = &mut self.db;
        self.runtime.block_on(async {
            if slot.is_none() {
                let mut c = tiberius::Config::new();
                c.host(config::get("db_host", "@@{db.host}"));
                c.port(config::get("db_port", "@@{db.port}").parse().unwrap_or(1433));
                c.database(config::get("db_name", "@@{db.database}"));
                c.authentication(tiberius::AuthMethod::sql_server(config::get("db_user", "@@{db.user}"), config::get("db_password", "")));
                c.trust_cert();
                let tcp = tokio::net::TcpStream::connect(c.get_addr()).await.map_err(|e| e.to_string())?;
                *slot = Some(tiberius::Client::connect(c, tcp.compat_write()).await.map_err(|e| e.to_string())?);
            }
            let Some(db) = slot.as_mut() else { return Err("not connected".into()) };
            let mut q = tiberius::Query::new(sql);
            for a in args {
                match a { Arg::Text(s) => q.bind(s), Arg::Int(n) => q.bind(n), Arg::Bool(b) => q.bind(b), Arg::Number(n) => q.bind(n) }
            }
            let result = match q.query(db).await { Ok(stream) => stream.into_first_result().await, Err(e) => Err(e) };
            let rows = match result {
                Ok(rows) => rows,
                Err(e) => { *slot = None; return Err(e.to_string()) } // reconnect on the next call
            };
            Ok(rows.iter().map(|r| kinds.iter().enumerate().map(|(i, kind)| match *kind {
                "int" => Value::Num(r.get::<i64, _>(i).unwrap_or(0).to_string()),
                "bool" => Value::Bool(r.get::<i16, _>(i).unwrap_or(0) != 0),
                "number" => number(r.get::<f64, _>(i)),
                _ => Value::Str(r.get::<&str, _>(i).unwrap_or("").to_string()),
            }).collect()).collect())
        })
    }
@@end

    /// Newest first. `filter`: exact matches; `q`: text that any field may contain.
    pub fn find(&mut self, name: &str, filter: &[(&str, &str)], q: &str, limit: usize, offset: usize) -> Result<Found, String> {
        let mut tests: Vec<String> = filter.iter().map(|(k, _)| format!("{k} = ?")).collect();
        let words: Vec<&str> = if q.is_empty() { Vec::new() } else { columns(name).into_iter().filter(|c| collection(name).is_some_and(|k| k.fields.iter().any(|f| f.name == *c)) && kind_of(name, c) == "text").collect() };
        if !words.is_empty() {
            tests.push(format!("({})", words.iter().map(|w| format!("LOWER({w}) LIKE ?")).collect::<Vec<_>>().join(" OR ")));
        }
        let args = || filter.iter().map(|(_, v)| Arg::Text(v.to_string())).chain(words.iter().map(|_| Arg::Text(format!("%{}%", q.to_lowercase())))).collect::<Vec<_>>();
        let cond = if tests.is_empty() { String::new() } else { format!(" WHERE {}", tests.join(" AND ")) };
@@if db.mssql
        let count = self.query(&format!("SELECT COUNT_BIG(*) FROM {name}{cond}"), args(), &["int"])?;
        let page = format!("OFFSET {offset} ROWS FETCH NEXT {limit} ROWS ONLY");
@@else
        let count = self.query(&format!("SELECT COUNT(*) FROM {name}{cond}"), args(), &["int"])?;
        let page = format!("LIMIT {limit} OFFSET {offset}");
@@end
        let total = count.first().and_then(|r| r[0].write("").parse().ok()).unwrap_or(0);
        let cols = columns(name);
        let kinds: Vec<&str> = cols.iter().map(|c| kind_of(name, c)).collect();
        let rows = self.query(&format!("SELECT {} FROM {name}{cond} ORDER BY created_at DESC, id DESC {page}", cols.join(", ")), args(), &kinds)?;
        Ok((rows.into_iter().map(|r| Value::Obj(cols.iter().map(ToString::to_string).zip(r).collect())).collect(), total))
    }

    pub fn insert(&mut self, name: &str, record: &Value) -> Result<(), String> {
        let cols = columns(name);
        let args = cols.iter().map(|c| arg(kind_of(name, c), record.get(c).unwrap_or(&Value::Null))).collect();
        self.query(&format!("INSERT INTO {name} ({}) VALUES ({})", cols.join(", "), vec!["?"; cols.len()].join(", ")), args, &[]).map(|_| ())
    }

    pub fn update(&mut self, name: &str, id: &str, values: &[(String, Value)]) -> Result<(), String> {
        let sets: Vec<String> = values.iter().map(|(k, _)| format!("{k} = ?")).collect();
        if sets.is_empty() {
            return Ok(());
        }
        let args = values.iter().map(|(k, v)| arg(kind_of(name, k), v)).chain([Arg::Text(id.into())]).collect();
        self.query(&format!("UPDATE {name} SET {} WHERE id = ?", sets.join(", ")), args, &[]).map(|_| ())
    }

    /// Deletes a record and everything that belongs to it.
    pub fn delete(&mut self, name: &str, id: &str) -> Result<(), String> {
        for c in SCHEMA.iter().filter(|c| c.parent == name) {
            for child in self.find(c.name, &[("parent_id", id)], "", 100_000, 0)?.0 {
                self.delete(c.name, &child.text("id"))?;
            }
        }
        self.query(&format!("DELETE FROM {name} WHERE id = ?"), vec![Arg::Text(id.into())], &[]).map(|_| ())
    }
}
@@end
