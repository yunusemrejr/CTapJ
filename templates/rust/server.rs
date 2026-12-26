//! HTTP server: static files from public/ and a JSON API under /api/.
//!
//! ```text
//! GET    /api/health                      is the server up?
@@if auth
//! GET    /api/me                          the signed-in user
//! POST   /api/signup, /api/login, /api/logout
@@end
@@if data
//! GET    /api/c/<collection>              list: ?q= &page= &size= &parent=
//! POST   /api/c/<collection>              create
//! GET    /api/c/<collection>/<id>         read   (PUT changes, DELETE deletes)
@@end
@@if tools
//! POST   /api/tools/<ability>             run a function from core.rs
@@end
//! ```

use std::collections::HashMap;
use std::io::{BufRead, BufReader, Read, Write};
use std::net::{TcpListener, TcpStream};
use std::path::PathBuf;
@@if data
use std::sync::Mutex;
use std::time::SystemTime;
@@end
use std::sync::Arc;
use std::time::Duration;

use crate::json::{self, obj, Value};
@@if data
use crate::store::{self, Collection, Store};
@@end
use crate::{config, NAME, VERSION};
@@if auth
use crate::sha256;
@@end

const MAX_BODY: usize = 2_000_000;

struct App {
    public: PathBuf,
@@if data
    store: Mutex<Store>,
@@end
@@if auth
    secret: Vec<u8>,
    attempts: Mutex<HashMap<String, Vec<i64>>>,
@@end
}

struct Request {
    method: String,
    path: String,
@@if data
    query: HashMap<String, String>,
@@end
    headers: HashMap<String, String>,
    body: Vec<u8>,
@@if auth
    address: String,
@@end
}

struct Response {
    status: u16,
    kind: &'static str,
    cache: &'static str,
    cookie: Option<String>,
    body: Vec<u8>,
}

/// An error the visitor should see, with its HTTP status.
struct Problem(u16, String);

fn problem<T>(status: u16, message: &str) -> Result<T, Problem> {
    Err(Problem(status, message.into()))
}

impl From<String> for Problem {
    fn from(message: String) -> Self {
        eprintln!("error: {message}");
        Problem(500, "Something went wrong on the server.".into())
    }
}

fn reply(status: u16, data: &Value) -> Response {
    Response { status, kind: "application/json; charset=utf-8", cache: "no-store", cookie: None, body: data.write("").into_bytes() }
}
@@if data

fn now() -> i64 {
    SystemTime::now().duration_since(SystemTime::UNIX_EPOCH).map_or(0, |d| d.as_secs() as i64)
}

/// Random bytes as hex. On Windows the operating system seeds the hasher keys used here.
fn random_hex(bytes: usize) -> String {
    let mut buf = vec![0u8; bytes];
    if std::fs::File::open("/dev/urandom").and_then(|mut f| f.read_exact(&mut buf)).is_err() {
        use std::hash::{BuildHasher, Hasher};
        for chunk in buf.chunks_mut(8) {
            let mut h = std::collections::hash_map::RandomState::new().build_hasher();
            h.write_i64(now());
            chunk.copy_from_slice(&h.finish().to_ne_bytes()[..chunk.len()]);
        }
    }
    buf.iter().map(|b| format!("{b:02x}")).collect()
}
@@end
@@if auth

// ---- accounts ------------------------------------------------------------------------------

const WEEK: i64 = 7 * 24 * 3600;

/// Signs session cookies. Created on first start and kept in data/secret.key.
fn load_secret() -> Result<Vec<u8>, String> {
    let file = config::data().join("secret.key");
    if let Ok(key) = std::fs::read(&file) {
        return Ok(key);
    }
    let key = random_hex(32);
    std::fs::write(&file, &key).map_err(|e| e.to_string())?;
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        let _ = std::fs::set_permissions(&file, std::fs::Permissions::from_mode(0o600));
    }
    Ok(key.into_bytes())
}

fn hash_password(password: &str, salt: &str) -> String {
    format!("{salt}${}", sha256::hex(&sha256::pbkdf2(password.as_bytes(), salt.as_bytes(), 600_000)))
}

fn public_user(u: Option<&Value>) -> Value {
    u.map_or(Value::Null, |u| obj(&["id", "name", "email", "role"].map(|k| (k, json::str(&u.text(k))))))
}

fn is_admin(user: Option<&Value>) -> bool {
    user.is_some_and(|u| u.text("role") == "admin")
}

impl App {
    fn sign(&self, body: &str) -> String {
        sha256::hex(&sha256::hmac(&self.secret, body.as_bytes()))
    }

    fn cookie(&self, value: &str, age: i64) -> String {
        format!("sid={value}; Max-Age={age}; Path=/; HttpOnly; SameSite=Lax{}", if config::get("cookie_secure", "") == "true" { "; Secure" } else { "" })
    }

    fn user_by(&self, key: &str, value: &str) -> Result<Option<Value>, String> {
        Ok(self.store.lock().unwrap().find("users", &[(key, value)], "", 1, 0)?.0.pop())
    }

    fn user_of(&self, r: &Request) -> Result<Option<Value>, String> {
        let cookies = r.headers.get("cookie").cloned().unwrap_or_default();
        let Some(token) = cookies.split(';').find_map(|c| c.trim().strip_prefix("sid=")) else { return Ok(None) };
        let parts: Vec<&str> = token.split('.').collect();
        let [id, until, mark] = parts[..] else { return Ok(None) };
        if !sha256::same(&self.sign(&format!("{id}.{until}")), mark) || until.parse::<i64>().unwrap_or(0) < now() {
            return Ok(None);
        }
        self.user_by("id", id)
    }

    fn signup(&self, v: &Value) -> Result<Value, Problem> {
        let (name, email, password) = (v.text("name").trim().to_string(), v.text("email").trim().to_lowercase(), v.text("password"));
        if name.is_empty() || name.len() > 80 || email.len() > 200 || !email.contains('@') {
            return problem(400, "Enter your name and a valid email address.");
        }
        if password.chars().count() < 8 {
            return problem(400, "Use a password with at least 8 characters.");
        }
        let hash = hash_password(&password, &random_hex(16));
        let mut store = self.store.lock().unwrap();
        if store.find("users", &[("email", &email)], "", 1, 0)?.1 > 0 {
            return problem(409, "This email address is already registered.");
        }
        let role = if store.find("users", &[], "", 1, 0)?.1 == 0 { "admin" } else { "user" }; // the first account runs the site
        let user = obj(&[("id", json::str(&random_hex(12))), ("name", json::str(&name)), ("email", json::str(&email)), ("password", json::str(&hash)), ("role", json::str(role)), ("created_at", Value::Num(now().to_string()))]);
        store.insert("users", &user)?;
        Ok(user)
    }

    fn login(&self, v: &Value, address: &str) -> Result<Value, Problem> {
        {
            let mut all = self.attempts.lock().unwrap();
            let recent = all.entry(address.into()).or_default();
            recent.retain(|t| *t > now() - 900);
            if recent.len() >= 10 {
                return problem(429, "Too many attempts. Try again in a few minutes.");
            }
        }
        let user = self.user_by("email", &v.text("email").trim().to_lowercase())?;
        let stored = user.as_ref().map_or("x$x".into(), |u| u.text("password")); // unknown accounts take just as long to answer
        let good = sha256::same(&hash_password(&v.text("password"), stored.split('$').next().unwrap_or("")), &stored);
        match user {
            Some(u) if good => Ok(u),
            _ => {
                self.attempts.lock().unwrap().entry(address.into()).or_default().push(now());
                problem(401, "Email or password is not correct.")
            }
        }
    }
}
@@elif data

fn is_admin(_: Option<&Value>) -> bool {
    false
}
@@end
@@if data

// ---- records -----------------------------------------------------------------------------------

fn allowed(rule: &str, user: Option<&Value>, record: Option<&Value>) -> bool {
    match rule {
        "public" => true,
        _ if is_admin(user) => true,
        "owner" => user.is_some_and(|u| record.is_none_or(|r| r.text("user_id") == u.text("id"))),
        "user" => user.is_some(),
        _ => false,
    }
}

/// Keeps known fields only, checks required ones and converts types.
fn clean(c: &Collection, v: &Value) -> Result<Vec<(String, Value)>, Problem> {
    let mut out = Vec::new();
    for f in c.fields {
        let (value, label) = (v.text(f.name), f.name.replace('_', " "));
        let checked = match f.kind {
            "bool" => Value::Bool(["true", "yes", "1"].contains(&value.as_str())),
            _ if value.trim().is_empty() && f.required => return Err(Problem(400, format!("Fill in: {label}."))),
            "number" if value.trim().is_empty() => Value::Null,
            "number" => match value.trim().parse::<f64>().ok().filter(|n| n.is_finite()) {
                Some(n) => Value::Num(n.to_string()),
                None => return Err(Problem(400, format!("This must be a number: {label}."))),
            },
            "email" if !value.is_empty() && !value.contains('@') => return problem(400, "Enter a valid email address."),
            _ if value.trim().is_empty() => json::str(""),
            kind => Value::Str(value.chars().take(if kind == "long" { 100_000 } else { 500 }).collect()),
        };
        out.push((f.name.to_string(), checked));
    }
    Ok(out)
}

impl App {
    /// Returns a record the user may read; a child is only as visible as its parent.
    fn fetch(&self, store: &mut Store, c: &Collection, id: &str, user: Option<&Value>) -> Result<Value, Problem> {
        let record = store.find(c.name, &[("id", id)], "", 1, 0)?.0.pop();
        let Some(record) = record.filter(|r| allowed(c.read, user, Some(r))) else { return problem(404, "This record does not exist or is private.") };
        if let Some(up) = store::collection(c.parent).filter(|_| !record.text("parent_id").is_empty()) {
            self.fetch(store, up, &record.text("parent_id"), user)?;
        }
        Ok(record)
    }

    fn records(&self, r: &Request, name: &str, id: &str, v: &Value, user: Option<&Value>) -> Result<Value, Problem> {
        let Some(c) = store::collection(name) else { return problem(404, "Unknown collection.") };
        let up = store::collection(c.parent);
        let denied = if user.is_some() { 403 } else { 401 };
        let mut store = self.store.lock().unwrap();
        let query = |k: &str| r.query.get(k).cloned().unwrap_or_default();
        if id.is_empty() && r.method == "GET" {
            let (parent, me) = (query("parent"), user.map(|u| u.text("id")).unwrap_or_default());
            let mut filter: Vec<(&str, &str)> = Vec::new();
            if !allowed(c.read, user, None) {
                return problem(denied, "Log in with an account that may see this.");
            }
            if c.read == "owner" && !is_admin(user) {
                filter.push(("user_id", &me));
            }
            if !parent.is_empty() {
                filter.push(("parent_id", &parent));
                if let Some(up) = up {
                    self.fetch(&mut store, up, &parent, user)?;
                }
            } else if up.is_some_and(|u| u.read != "public") && !is_admin(user) {
                return problem(400, "Name the parent record.");
            }
            let size = query("size").parse().unwrap_or(20usize).clamp(1, 100);
            let page = query("page").parse().unwrap_or(1usize).clamp(1, 1_000_000);
            let (items, total) = store.find(c.name, &filter, &query("q"), size, (page - 1) * size)?;
            return Ok(obj(&[("items", Value::Arr(items)), ("total", Value::Num(total.to_string())), ("page", Value::Num(page.to_string())), ("size", Value::Num(size.to_string()))]));
        }
        if id.is_empty() && r.method == "POST" {
            if !allowed(c.create, user, None) {
                return problem(denied, "Log in with an account that may add this.");
            }
            let parent = if up.is_some() { v.text("parent_id") } else { String::new() };
            if let Some(up) = up {
                self.fetch(&mut store, up, &parent, user)?;
            }
            let of_user = |k: &str| json::str(&user.map(|u| u.text(k)).unwrap_or_default());
            let mut record = vec![("id".to_string(), json::str(&random_hex(12))), ("parent_id".into(), json::str(&parent)), ("user_id".into(), of_user("id")), ("author".into(), of_user("name")), ("created_at".into(), Value::Num(now().to_string()))];
            record.extend(clean(c, v)?);
            let record = Value::Obj(record);
            store.insert(c.name, &record)?;
            return Ok(record);
        }
        let mut record = self.fetch(&mut store, c, id, user)?;
        if r.method == "GET" {
            return Ok(record);
        }
@@if auth
        let owner = record.text("user_id");
        if !is_admin(user) && !user.is_some_and(|u| !owner.is_empty() && owner == u.text("id")) {
            return problem(denied, "Only the author or an administrator can change this.");
        }
@@elif !local
        if r.method != "GET" {
            return problem(403, "Records cannot be changed here: this site has no accounts.");
        }
@@end
        match r.method.as_str() {
            "PUT" => {
                if let Value::Obj(members) = v {
                    let mut merged = record.clone();
                    members.iter().for_each(|(k, x)| merged.set(k, x.clone()));
                    let values = clean(c, &merged)?;
                    store.update(c.name, id, &values)?;
                    values.iter().for_each(|(k, x)| record.set(k, x.clone()));
                }
                Ok(record)
            }
            "DELETE" => {
                store.delete(c.name, id)?;
                Ok(obj(&[("ok", Value::Bool(true))]))
            }
            _ => problem(405, "Method not allowed."),
        }
    }
}
@@end

// ---- HTTP ------------------------------------------------------------------------------------------

fn decode(s: &str) -> Option<String> {
    let (b, mut out, mut i) = (s.as_bytes(), Vec::new(), 0);
    while i < b.len() {
        if b[i] == b'%' {
            out.push(u8::from_str_radix(std::str::from_utf8(b.get(i + 1..i + 3)?).ok()?, 16).ok()?);
            i += 3;
        } else {
            out.push(b[i]);
            i += 1;
        }
    }
    String::from_utf8(out).ok()
}

impl App {
    fn static_file(&self, path: &str) -> Response {
        let last = path.rsplit('/').next().unwrap_or("");
        let name = if last.is_empty() { format!("{path}index.html") } else if last.contains('.') { path.into() } else { format!("{path}.html") };
        let mut file = self.public.join(name.trim_start_matches('/'));
        let mut status = 200;
        if !file.is_file() {
            status = 404;
            file = self.public.join("404.html");
        }
        let kind = match file.extension().and_then(|e| e.to_str()).unwrap_or("").to_lowercase().as_str() {
            "html" => "text/html; charset=utf-8",
            "css" => "text/css; charset=utf-8",
            "js" => "text/javascript; charset=utf-8",
            "json" => "application/json",
            "webmanifest" => "application/manifest+json",
            "png" => "image/png",
            "jpg" | "jpeg" => "image/jpeg",
            "svg" => "image/svg+xml",
            "bmp" => "image/bmp",
            "ico" => "image/x-icon",
            "txt" => "text/plain; charset=utf-8",
            _ => "application/octet-stream",
        };
        Response { status, kind, cache: "no-cache", cookie: None, body: std::fs::read(file).unwrap_or_default() }
    }

    fn api(&self, r: &Request) -> Result<Response, Problem> {
        let mut parts = r.path.split('/').skip(2);
        let (area, _name, _id) = (parts.next().unwrap_or(""), parts.next().unwrap_or(""), parts.next().unwrap_or(""));
        let _body = if r.method == "GET" {
            Value::Obj(Vec::new())
        } else {
            // Browsers cannot send this type across sites without asking first: it stops CSRF.
            if !r.headers.get("content-type").is_some_and(|t| t.starts_with("application/json")) {
                return problem(415, "Send JSON.");
            }
            let text = String::from_utf8_lossy(&r.body);
            match json::parse(if text.trim().is_empty() { "{}" } else { &text }) {
                Ok(Value::Obj(o)) => Value::Obj(o),
                Ok(_) => return problem(400, "Expected a JSON object."),
                Err(_) => return problem(400, "The JSON is not valid."),
            }
        };
@@if auth
        let user = self.user_of(r)?;
@@elif data
        let user: Option<Value> = None;
@@end
        match (area, r.method.as_str()) {
            ("health", _) => Ok(reply(200, &obj(&[("ok", Value::Bool(true)), ("name", json::str(NAME)), ("version", json::str(VERSION))]))),
@@if auth
            ("me", _) => Ok(reply(200, &obj(&[("user", public_user(user.as_ref()))]))),
            ("signup" | "login", "POST") => {
                let u = if area == "signup" { self.signup(&_body)? } else { self.login(&_body, &r.address)? };
                let token = format!("{}.{}", u.text("id"), now() + WEEK);
                let mut res = reply(200, &obj(&[("user", public_user(Some(&u)))]));
                res.cookie = Some(self.cookie(&format!("{token}.{}", self.sign(&token)), WEEK));
                Ok(res)
            }
            ("logout", "POST") => {
                let mut res = reply(200, &obj(&[("ok", Value::Bool(true))]));
                res.cookie = Some(self.cookie("", 0));
                Ok(res)
            }
@@end
@@if data
            ("c", method) => Ok(reply(if method == "POST" { 201 } else { 200 }, &self.records(r, _name, _id, &_body, user.as_ref())?)),
@@end
@@if tools
            ("tools", "POST") => {
                let args = match &_body {
                    Value::Obj(o) => o.iter().map(|(k, _)| (k.clone(), _body.text(k))).collect(),
                    _ => HashMap::new(),
                };
                match crate::core::run(_name, &args) {
                    Ok(out) => Ok(reply(200, &obj(&[("output", json::str(&out))]))),
                    Err(e) => Err(Problem(400, e)),
                }
            }
@@end
            _ => problem(404, "Not found."),
        }
    }

    fn handle(&self, r: &Request) -> Response {
        let result = (|| {
@@if local
            // Only this computer may talk to the app, whatever name it was reached by.
            let host = r.headers.get("host").map_or("", |h| h.split(':').next().unwrap_or(""));
            if host != "127.0.0.1" && host != "localhost" {
                return problem(403, "This app only answers on this computer.");
            }
@@end
            if !r.path.starts_with('/') || r.path.contains(['\0', '\\']) || r.path.split('/').any(|p| p == "..") {
                return problem(400, "Bad address.");
            }
            if r.path.starts_with("/api/") {
                return self.api(r);
            }
            if r.method != "GET" {
                return problem(405, "Method not allowed.");
            }
            Ok(self.static_file(&r.path))
        })();
        result.unwrap_or_else(|Problem(status, message)| reply(status, &obj(&[("error", json::str(&message))])))
    }
}

/// Reads one request. None means the client sent nothing useful.
fn read_request(stream: &TcpStream) -> Option<(Request, bool)> {
    let mut input = BufReader::new(stream.take((MAX_BODY + 65536) as u64));
    let mut line = String::new();
    input.read_line(&mut line).ok()?;
    let mut words = line.split_whitespace();
    let (method, target) = (words.next()?.to_string(), words.next()?.to_string());
    let mut headers = HashMap::new();
    loop {
        line.clear();
        if input.read_line(&mut line).ok()? == 0 || headers.len() > 100 {
            return None;
        }
        match line.trim_end().split_once(':') {
            Some((k, v)) => headers.insert(k.to_lowercase(), v.trim().to_string()),
            None => break,
        };
    }
    let size = headers.get("content-length").and_then(|n| n.parse::<usize>().ok()).unwrap_or(0).min(MAX_BODY);
    let mut body = vec![0; size];
    input.read_exact(&mut body).ok()?;
    let (path, _query) = target.split_once('?').unwrap_or((&target, ""));
@@if data
    let query = _query.split('&').filter_map(|p| p.split_once('=')).filter_map(|(k, v)| Some((decode(k)?, decode(&v.replace('+', " "))?))).collect();
@@end
    let head = method == "HEAD";
@@if auth
    let address = stream.peer_addr().map(|a| a.ip().to_string()).unwrap_or_default();
@@end
    Some((Request { method: if head { "GET".into() } else { method }, path: decode(path).unwrap_or_default(), headers, body@@{?data:, query}@@{?auth:, address} }, head))
}

fn serve_one(app: &App, mut stream: TcpStream) {
    let _ = stream.set_read_timeout(Some(Duration::from_secs(20)));
    let Some((request, head)) = read_request(&stream) else { return };
    let r = app.handle(&request);
    let reason = match r.status { 200 => "OK", 201 => "Created", 400 => "Bad Request", 401 => "Unauthorized", 403 => "Forbidden", 404 => "Not Found", 500 => "Internal Server Error", _ => "Error" };
    let mut out = format!(
        "HTTP/1.1 {} {reason}\r\nContent-Type: {}\r\nContent-Length: {}\r\nCache-Control: {}\r\nConnection: close\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: same-origin\r\nX-Frame-Options: SAMEORIGIN\r\nContent-Security-Policy: default-src 'self'; img-src 'self' data: https:; style-src 'self' 'unsafe-inline' https://fonts.googleapis.com; font-src 'self' https://fonts.gstatic.com\r\n",
        r.status, r.kind, r.body.len(), r.cache
    );
    if let Some(c) = r.cookie {
        out += &format!("Set-Cookie: {c}\r\n");
    }
    let _ = stream.write_all((out + "\r\n").as_bytes());
    if !head {
        let _ = stream.write_all(&r.body);
    }
    if config::get("log", "") == "true" {
        println!("{} {} {}", request.method, request.path, r.status);
    }
}

pub fn run() -> u8 {
    let (host, port) = (config::get("host", "127.0.0.1"), config::get("port", "@@{port}"));
    let app = (|| -> Result<App, String> {
        Ok(App {
            public: config::root().join("public"),
@@if data
            store: Mutex::new(Store::open()?),
@@end
@@if auth
            secret: load_secret()?,
            attempts: Mutex::default(),
@@end
        })
    })();
    let app = match app {
        Ok(app) => Arc::new(app),
        Err(e) => {
            eprintln!("The storage could not be opened: {e}");
            return 1;
        }
    };
    let listener = match TcpListener::bind(format!("{host}:{port}")) {
        Ok(l) => l,
        Err(e) => {
            eprintln!("Cannot use port {port}: {e}. Change it in @@{cfg.file}.");
            return 1;
        }
    };
    let url = format!("http://{}:{port}", if host == "0.0.0.0" { "127.0.0.1" } else { &host });
    println!("{NAME} is running at {url}  (stop with Ctrl+C)");
@@if local
    if config::get("open_window", "true") == "true" {
        let mut open = match std::env::consts::OS {
            "macos" => std::process::Command::new("open"),
            "windows" => {
                let mut c = std::process::Command::new("rundll32");
                c.arg("url.dll,FileProtocolHandler");
                c
            }
            _ => std::process::Command::new("xdg-open"),
        };
        let _ = open.arg(&url).spawn();
    }
@@end
    for stream in listener.incoming().flatten() {
        let app = Arc::clone(&app);
        std::thread::spawn(move || serve_one(&app, stream));
    }
    0
}
