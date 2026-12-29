//! What @@{app.name|comment} can do.
//!
//! Every ability is a plain function that takes text and returns text. `COMMANDS` describes
//! them, so the interface can list, document and call them. To add your own: write a
//! function, then add an entry to `COMMANDS`.

use std::collections::HashMap;
@@if need.walk
use std::path::{Path, PathBuf};
@@elif need.notes || use.hash_file
use std::path::PathBuf;
@@end
@@if use.json_to_yaml || use.csv_to_json || use.json_to_csv

use crate::json::{self, Value};
@@elif need.json

use crate::json;
@@end
@@if need.sha
use crate::sha256;
@@end

pub type Args = HashMap<String, String>;
pub type Outcome = Result<String, String>;

#[allow(dead_code)] // each interface uses the parts it needs
pub struct Param {
    pub name: &'static str,
    pub label: &'static str,
    pub kind: &'static str,
    pub default: &'static str,
    pub choices: &'static [&'static str],
}

#[allow(dead_code)]
pub struct Command {
    pub id: &'static str,
    pub name: &'static str,
    pub title: &'static str,
@@if term
    pub help: &'static str,
@@end
    pub params: &'static [Param],
    pub run: fn(&Args) -> Outcome,
}

pub const COMMANDS: &[Command] = &[
@@for c in cmds
    Command {
        id: "@@{c.id}",
        name: "@@{c.name}",
        title: "@@{c.title|json}",
@@if term
        help: "@@{c.help|json}",
@@end
        run: @@{c.id},
        params: &[
@@for p in c.params
            Param { name: "@@{p.name}", label: "@@{p.label|json}", kind: "@@{p.type}", default: "@@{p.default|json}", choices: &[@@{p.choice_quoted}] },
@@end
        ],
    },
@@end
];

/// Runs a command by id or name. Missing values fall back to their defaults.
pub fn run(id: &str, args: &Args) -> Outcome {
    let c = COMMANDS.iter().find(|c| c.id == id || c.name == id).ok_or_else(|| format!("Unknown command: {id}"))?;
    let values = c.params.iter().map(|p| (p.name.to_string(), args.get(p.name).cloned().unwrap_or_else(|| p.default.to_string()))).collect();
    (c.run)(&values)
}
@@if use.find_files || use.search_text || use.port_scan

const LIMIT: usize = 2000; // most lines any search returns
@@end
@@if need.walk || need.notes || use.hash_file

fn home() -> PathBuf {
    std::env::var_os("HOME").or_else(|| std::env::var_os("USERPROFILE")).map(PathBuf::from).unwrap_or_default()
}
@@end
@@if need.walk || use.hash_file

fn resolve(path: &str) -> PathBuf {
    match path.strip_prefix('~') {
        Some(rest) if rest.is_empty() || rest.starts_with('/') => home().join(rest.trim_start_matches('/')),
        _ => PathBuf::from(if path.is_empty() { "." } else { path }),
    }
}
@@end
@@if need.walk

/// Every regular file below a folder, skipping hidden folders and links.
fn files(folder: &str) -> Result<Vec<PathBuf>, String> {
    fn walk(dir: &Path, out: &mut Vec<PathBuf>) {
        let mut all: Vec<_> = std::fs::read_dir(dir).into_iter().flatten().flatten().collect();
        all.sort_by_key(std::fs::DirEntry::file_name);
        let kind = |e: &std::fs::DirEntry| e.file_type().ok();
        out.extend(all.iter().filter(|e| kind(e).is_some_and(|t| t.is_file())).map(std::fs::DirEntry::path));
        for e in all.iter().filter(|e| kind(e).is_some_and(|t| t.is_dir()) && !file_name(&e.path()).starts_with('.')) {
            walk(&e.path(), out);
        }
    }
    let root = resolve(folder);
    if !root.is_dir() {
        return Err(format!("Folder not found: {}", root.display()));
    }
    let mut out = Vec::new();
    walk(&root, &mut out);
    Ok(out)
}

fn file_name(path: &Path) -> String {
    path.file_name().unwrap_or_default().to_string_lossy().into_owned()
}
@@end
@@if use.find_files || use.disk_usage

fn size_of(path: &Path) -> u64 {
    path.metadata().map_or(0, |m| m.len())
}

fn size_text(n: u64) -> String {
    if n < 1024 {
        return format!("{n} B");
    }
    let (mut f, mut unit) = (n as f64, "");
    for u in ["KB", "MB", "GB", "TB"] {
        f /= 1024.0;
        unit = u;
        if f < 1024.0 {
            break;
        }
    }
    format!("{f:.1} {unit}")
}
@@end
@@if use.search_text || use.replace_in_files

/// File content, or None for binary files, other encodings and anything unreadable.
fn read_text(path: &Path) -> Option<String> {
    let data = std::fs::read(path).ok()?;
    if data.iter().take(4096).any(|b| *b == 0) {
        return None;
    }
    String::from_utf8(data).ok()
}
@@end
@@if need.csv

/// Header and rows. The separator (comma, semicolon or tab) is detected.
fn table(text: &str) -> Result<(Vec<String>, Vec<Vec<String>>), String> {
    let first = text.lines().next().unwrap_or("");
    let sep = [',', ';', '\t'].into_iter().rev().max_by_key(|c| first.matches(*c).count()).unwrap_or(',');
    let (mut rows, mut row, mut cell, mut quoted) = (Vec::new(), Vec::new(), String::new(), false);
    let mut chars = text.chars().peekable();
    loop {
        let c = chars.next();
        match c {
            Some('"') if quoted => {
                if chars.peek() == Some(&'"') {
                    cell.push('"');
                    chars.next();
                } else {
                    quoted = false;
                }
            }
            Some(x) if quoted => cell.push(x),
            Some('"') if cell.is_empty() => quoted = true,
            Some(x) if x == sep => row.push(std::mem::take(&mut cell)),
            Some('\n') | None => {
                row.push(std::mem::take(&mut cell));
                if row.len() > 1 || !row[0].is_empty() {
                    rows.push(std::mem::take(&mut row));
                }
                row.clear();
                if c.is_none() {
                    break;
                }
            }
            Some('\r') => {}
            Some(x) => cell.push(x),
        }
    }
    if rows.is_empty() {
        return Err("Paste a table with a header row first.".into());
    }
    let head = rows.remove(0);
    for r in &mut rows {
        while r.len() < head.len() {
            r.push(String::new());
        }
    }
    Ok((head, rows))
}
@@end
@@if use.csv_stats || use.csv_sort

fn number(s: &str) -> Option<f64> {
    s.trim().parse().ok().filter(|n: &f64| n.is_finite())
}
@@end
@@if use.json_to_csv || use.csv_filter || use.csv_sort

fn write_csv<'a>(rows: impl IntoIterator<Item = &'a Vec<String>>) -> String {
    let cell = |c: &String| if c.contains([',', '"', '\r', '\n']) { format!("\"{}\"", c.replace('"', "\"\"")) } else { c.clone() };
    rows.into_iter().map(|r| r.iter().map(cell).collect::<Vec<_>>().join(",") + "\n").collect()
}
@@end
@@if use.csv_filter || use.csv_sort

fn column(head: &[String], name: &str) -> Result<usize, String> {
    head.iter().position(|h| h.trim().to_lowercase() == name.trim().to_lowercase()).ok_or_else(|| format!("No column named '{name}'. Columns: {}", head.join(", ")))
}
@@end
@@if use.http_request

/// Uses the curl program, which ships with Linux, macOS and Windows 10 or newer.
fn http_request(a: &Args) -> Outcome {
    use std::io::Write;
    use std::process::{Command as Program, Stdio};
    let url = if a["url"].contains("://") { a["url"].clone() } else { format!("https://{}", a["url"]) };
    if !url.starts_with("http://") && !url.starts_with("https://") {
        return Err("Only http and https addresses are supported.".into());
    }
    let (method, body) = (a["method"].to_uppercase(), &a["body"]);
    let mut p = Program::new("curl");
    p.args(["--silent", "--show-error", "--include", "--max-time", "30", "--user-agent", "@@{app.slug}/@@{app.version|json}", "--header", "Expect:"]);
    if method == "HEAD" { p.arg("--head") } else { p.args(["--request", &method]) };
    for line in a["headers"].lines().filter(|l| l.contains(':')) {
        p.args(["--header", line]);
    }
    if !body.is_empty() {
        if !a["headers"].to_lowercase().contains("content-type:") {
            p.args(["--header", if body.starts_with(['{', '[']) { "Content-Type: application/json" } else { "Content-Type: text/plain" }]);
        }
        p.args(["--data-binary", "@-"]);
    }
    let mut child = p.args(["--", &url]).stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::piped()).spawn().map_err(|_| "Please install curl first.")?;
    if let Some(mut pipe) = child.stdin.take() {
        let _ = pipe.write_all(body.as_bytes());
    }
    let out = child.wait_with_output().map_err(|e| e.to_string())?;
    if !out.status.success() {
        return Err(format!("Request failed: {}", String::from_utf8_lossy(&out.stderr).trim()));
    }
    let text = String::from_utf8_lossy(&out.stdout).into_owned();
    let (head, rest) = text.split_once("\r\n\r\n").unwrap_or((&text, ""));
    let head = head.replace('\r', "");
    let status = head.split_once(' ').map_or("", |x| x.1);
    Ok(format!("HTTP {status}\n\n{rest}"))
}
@@end
@@if use.port_scan || use.dns_lookup

fn addresses(host: &str) -> Result<Vec<std::net::IpAddr>, String> {
    use std::net::ToSocketAddrs;
    let mut found: Vec<_> = (host.trim(), 0).to_socket_addrs().map_err(|_| format!("No address found for {host}"))?.map(|a| a.ip()).collect();
    found.sort();
    found.dedup();
    Ok(found)
}
@@end
@@if use.port_scan

fn port_scan(a: &Args) -> Outcome {
    use std::net::{SocketAddr, TcpStream};
    use std::sync::atomic::{AtomicUsize, Ordering};
    let mut wanted: Vec<u16> = Vec::new();
    for part in a["ports"].replace(' ', "").split(',').filter(|p| !p.is_empty()) {
        let (low, high) = part.split_once('-').unwrap_or((part, part));
        let port = |s: &str| s.parse::<u16>().map_err(|_| format!("Not a port: {part}"));
        wanted.extend((port(low)?..=port(high)?).filter(|p| *p > 0));
    }
    wanted.truncate(LIMIT);
    let ip = addresses(&a["host"])?.into_iter().next().ok_or("No address found.")?;
    let (next, open) = (AtomicUsize::new(0), std::sync::Mutex::new(Vec::new()));
    std::thread::scope(|s| {
        for _ in 0..wanted.len().min(64) {
            s.spawn(|| {
                while let Some(&p) = wanted.get(next.fetch_add(1, Ordering::Relaxed)) {
                    if TcpStream::connect_timeout(&SocketAddr::new(ip, p), std::time::Duration::from_millis(600)).is_ok() {
                        open.lock().unwrap().push(p);
                    }
                }
            });
        }
    });
    let mut open = open.into_inner().unwrap();
    open.sort_unstable();
    let lines: String = open.iter().map(|p| format!("{p}\topen\n")).collect();
    Ok(format!("{lines}{} of {} ports open on {} ({ip})", open.len(), wanted.len(), a["host"]))
}
@@end
@@if use.dns_lookup

fn dns_lookup(a: &Args) -> Outcome {
    Ok(addresses(&a["host"])?.iter().map(ToString::to_string).collect::<Vec<_>>().join("\n"))
}
@@end
@@if use.find_files

fn find_files(a: &Args) -> Outcome {
    let pattern = a["pattern"].to_lowercase();
    let mut hits: Vec<String> = files(&a["dir"])?.iter().filter(|p| file_name(p).to_lowercase().contains(&pattern)).take(LIMIT).map(|p| format!("{}\t{}", p.display(), size_text(size_of(p)))).collect();
    hits.push(format!("{} files", hits.len()));
    Ok(hits.join("\n"))
}
@@end
@@if use.search_text

fn search_text(a: &Args) -> Outcome {
    let query = &a["query"];
    if query.is_empty() {
        return Err("Enter the text to search for.".into());
    }
    let mut hits = Vec::new();
    for path in files(&a["dir"])? {
        let Some(text) = read_text(&path) else { continue };
        for (i, line) in text.lines().enumerate().filter(|(_, l)| l.contains(query.as_str())) {
            if hits.len() < LIMIT {
                hits.push(format!("{}:{}: {}", path.display(), i + 1, line.trim().chars().take(200).collect::<String>()));
            }
        }
    }
    hits.push(format!("{} matches", hits.len()));
    Ok(hits.join("\n"))
}
@@end
@@if use.bulk_rename

fn bulk_rename(a: &Args) -> Outcome {
    let (find, replace, apply) = (&a["find"], &a["replace"], a["apply"] == "yes");
    if find.is_empty() || replace.contains('/') {
        return Err("Enter the text to find. The new text cannot contain a slash.".into());
    }
    let (mut lines, mut count) = (Vec::new(), 0);
    for path in files(&a["dir"])? {
        let name = file_name(&path);
        if !name.contains(find.as_str()) {
            continue;
        }
        let new = name.replace(find.as_str(), replace);
        let target = path.with_file_name(&new);
        if target.exists() {
            lines.push(format!("skipped, already exists: {}", target.display()));
            continue;
        }
        lines.push(format!("{} -> {new}", path.display()));
        count += 1;
        if apply {
            std::fs::rename(&path, &target).map_err(|e| e.to_string())?;
        }
    }
    lines.push(format!("{count} files {}", if apply { "renamed" } else { "would be renamed. Turn on 'Apply changes' to do it." }));
    Ok(lines.join("\n"))
}
@@end
@@if use.replace_in_files

fn replace_in_files(a: &Args) -> Outcome {
    let (find, apply) = (&a["find"], a["apply"] == "yes");
    if find.is_empty() {
        return Err("Enter the text to find.".into());
    }
    let (mut lines, mut total) = (Vec::new(), 0);
    for path in files(&a["dir"])? {
        let Some(text) = read_text(&path) else { continue };
        let count = text.matches(find.as_str()).count();
        if count == 0 {
            continue;
        }
        lines.push(format!("{}: {count}", path.display()));
        total += count;
        if apply {
            std::fs::write(&path, text.replace(find.as_str(), &a["replace"])).map_err(|e| e.to_string())?;
        }
    }
    lines.push(format!("{total} matches {}", if apply { "replaced" } else { "would be replaced. Turn on 'Apply changes' to do it." }));
    Ok(lines.join("\n"))
}
@@end
@@if use.hash_file

fn hash_file(a: &Args) -> Outcome {
    use std::io::Read;
    let mut f = std::fs::File::open(resolve(&a["path"])).map_err(|e| format!("{}: {e}", a["path"]))?;
    let (mut hash, mut buf) = (sha256::Sha256::new(), vec![0; 65536]);
    loop {
        match f.read(&mut buf).map_err(|e| e.to_string())? {
            0 => return Ok(format!("{}  {}", sha256::hex(&hash.finish()), a["path"])),
            n => hash.update(&buf[..n]),
        }
    }
}
@@end
@@if use.disk_usage

fn disk_usage(a: &Args) -> Outcome {
    let (root, mut sizes) = (resolve(&a["dir"]), Vec::<(String, u64)>::new());
    for path in files(&a["dir"])? {
        let rel = path.strip_prefix(&root).unwrap_or(&path);
        let mut parts = rel.iter();
        let mut name = parts.next().unwrap_or_default().to_string_lossy().into_owned();
        if parts.next().is_some() {
            name.push('/');
        }
        match sizes.iter_mut().find(|s| s.0 == name) {
            Some(s) => s.1 += size_of(&path),
            None => sizes.push((name, size_of(&path))),
        }
    }
    let total = sizes.iter().map(|s| s.1).sum();
    sizes.sort_by_key(|s| std::cmp::Reverse(s.1));
    sizes.push(("total".into(), total));
    Ok(sizes.iter().map(|(name, n)| format!("{:>10}  {name}", size_text(*n))).collect::<Vec<_>>().join("\n"))
}
@@end
@@if use.json_format

fn json_format(a: &Args) -> Outcome {
    Ok(json::parse(&a["text"])?.write("  "))
}
@@end
@@if use.markdown_to_html

fn escape(s: &str) -> String {
    s.replace('&', "&amp;").replace('<', "&lt;").replace('>', "&gt;").replace('"', "&quot;").replace('\'', "&#x27;")
}

/// Turns text between two markers into an element, for example **bold**.
fn wrap(s: &str, mark: &str, tag: &str) -> String {
    let (mut out, mut rest) = (String::new(), s);
    while let Some((before, after)) = rest.split_once(mark) {
        match after.split_once(mark).filter(|(inside, _)| !inside.is_empty()) {
            Some((inside, tail)) => {
                out += &format!("{before}<{tag}>{inside}</{tag}>");
                rest = tail;
            }
            None => {
                out += &format!("{before}{mark}");
                rest = after;
            }
        }
    }
    out + rest
}

fn links(s: &str) -> String {
    let (mut out, mut rest) = (String::new(), s);
    while let Some(open) = rest.find('[') {
        let parsed = rest[open..].split_once("](").and_then(|(label, tail)| tail.split_once(')').map(|(url, tail)| (&label[1..], url, tail)));
        match parsed.filter(|(_, url, _)| ["http://", "https://", "/", "#", "mailto:"].iter().any(|p| url.starts_with(p)) && !url.contains(' ')) {
            Some((label, url, tail)) => {
                out += &format!("{}<a href=\"{url}\">{label}</a>", &rest[..open]);
                rest = tail;
            }
            None => {
                out += &rest[..=open];
                rest = &rest[open + 1..];
            }
        }
    }
    out + rest
}

fn markdown_to_html(a: &Args) -> Outcome {
    let inline = |s: &str| links(&wrap(&wrap(&wrap(&escape(s), "`", "code"), "**", "strong"), "*", "em"));
    let (mut out, mut para, mut in_list, mut in_code) = (Vec::new(), Vec::new(), false, false);
    for line in a["text"].lines().chain([""]) {
        let t = line.trim();
        let fence = line.starts_with("```");
        let item = (!in_code).then(|| t.strip_prefix("- ").or_else(|| t.strip_prefix("* "))).flatten();
        let level = line.bytes().take_while(|b| *b == b'#').count();
        let heading = (1..=6).contains(&level) && line[level..].starts_with(' ');
        if in_code && !fence {
            out.push(escape(line));
            continue;
        }
        if !fence && item.is_none() && !heading && !t.is_empty() {
            para.push(t);
            continue;
        }
        if !para.is_empty() {
            out.push(format!("<p>{}</p>", inline(&para.join(" "))));
            para.clear();
        }
        if in_list && item.is_none() {
            out.push("</ul>".into());
            in_list = false;
        }
        if fence {
            out.push(if in_code { "</code></pre>" } else { "<pre><code>" }.into());
            in_code = !in_code;
        } else if let Some(item) = item {
            if !in_list {
                out.push("<ul>".into());
            }
            in_list = true;
            out.push(format!("<li>{}</li>", inline(item.trim())));
        } else if heading {
            out.push(format!("<h{level}>{}</h{level}>", inline(line[level..].trim())));
        }
    }
    Ok(out.join("\n"))
}
@@end
@@if use.text_stats

fn text_stats(a: &Args) -> Outcome {
    let t = &a["text"];
    let words = t.split_whitespace().count();
    Ok(format!("Lines\t{}\nWords\t{words}\nCharacters\t{}\nBytes\t{}\nReading time\t{} min", t.lines().count(), t.chars().count(), t.len(), ((words + 110) / 220).max(1)))
}
@@end
@@if use.sort_lines

fn sort_lines(a: &Args) -> Outcome {
    let mut lines: Vec<&str> = a["text"].lines().collect();
    lines.sort_unstable();
    if a["unique"] == "yes" {
        lines.dedup();
    }
    Ok(lines.join("\n"))
}
@@end
@@if use.json_to_yaml

fn yaml_scalar(v: &Value) -> String {
    if let Value::Str(s) = v {
        let plain = s.starts_with(|c: char| c.is_ascii_alphabetic() || c == '_') && s.trim() == s && s.chars().all(|c| c.is_ascii_alphanumeric() || "_ ./@-".contains(c));
        if plain && !["true", "false", "null", "yes", "no", "on", "off"].contains(&s.to_lowercase().as_str()) {
            return s.clone();
        }
    }
    v.write("")
}

fn yaml_lines(v: &Value, pad: &str) -> Vec<String> {
    let nested = |v: &Value| matches!(v, Value::Arr(a) if !a.is_empty()) || matches!(v, Value::Obj(o) if !o.is_empty());
    let deeper = format!("{pad}  ");
    let mut out = Vec::new();
    match v {
        Value::Obj(o) => {
            for (k, x) in o {
                let key = yaml_scalar(&Value::Str(k.clone()));
                if nested(x) {
                    out.push(format!("{pad}{key}:"));
                    out.extend(yaml_lines(x, &deeper));
                } else {
                    out.push(format!("{pad}{key}: {}", yaml_scalar(x)));
                }
            }
        }
        Value::Arr(a) => {
            for x in a {
                if nested(x) {
                    let mut inner = yaml_lines(x, &deeper);
                    inner[0] = format!("{pad}- {}", inner[0].trim_start()); // first member next to the dash
                    out.extend(inner);
                } else {
                    out.push(format!("{pad}- {}", yaml_scalar(x)));
                }
            }
        }
        _ => {}
    }
    if out.is_empty() {
        out.push(yaml_scalar(v));
    }
    out
}

fn json_to_yaml(a: &Args) -> Outcome {
    Ok(yaml_lines(&json::parse(&a["text"])?, "").join("\n"))
}
@@end
@@if use.csv_to_json

fn csv_to_json(a: &Args) -> Outcome {
    let (head, rows) = table(&a["text"])?;
    let value = |s: &String| if json::is_number(s) { Value::Num(s.clone()) } else { Value::Str(s.clone()) };
    Ok(Value::Arr(rows.iter().map(|r| Value::Obj(head.iter().cloned().zip(r.iter().map(value)).collect())).collect()).write("  "))
}
@@end
@@if use.json_to_csv

fn json_to_csv(a: &Args) -> Outcome {
    let expected = || String::from("Expected an array of objects, like [{\"name\": \"Ada\"}].");
    let Value::Arr(list) = json::parse(&a["text"])? else { return Err(expected()) };
    let (mut head, mut objects) = (Vec::<String>::new(), Vec::new());
    for item in &list {
        let Value::Obj(o) = item else { return Err(expected()) };
        for (k, _) in o {
            if !head.contains(k) {
                head.push(k.clone());
            }
        }
        objects.push(o);
    }
    let cell = |v: Option<&Value>| match v {
        None | Some(Value::Null) => String::new(),
        Some(Value::Str(s)) => s.clone(),
        Some(v) => v.write(""),
    };
    let rows: Vec<Vec<String>> = objects.iter().map(|o| head.iter().map(|k| cell(o.iter().find(|m| m.0 == *k).map(|m| &m.1))).collect()).collect();
    Ok(write_csv(std::iter::once(&head).chain(&rows)))
}
@@end
@@if need.b64

const BASE64: &[u8; 64] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
@@end
@@if use.base64_encode

fn base64_encode(a: &Args) -> Outcome {
    let mut out = String::new();
    for c in a["text"].as_bytes().chunks(3) {
        let n = u32::from(c[0]) << 16 | u32::from(*c.get(1).unwrap_or(&0)) << 8 | u32::from(*c.get(2).unwrap_or(&0));
        for i in 0..4 {
            out.push(if i > c.len() { '=' } else { BASE64[(n >> (18 - 6 * i) & 63) as usize] as char });
        }
    }
    Ok(out)
}
@@end
@@if use.base64_decode

fn base64_decode(a: &Args) -> Outcome {
    let bad = || String::from("This is not valid Base64.");
    let text: Vec<u8> = a["text"].bytes().filter(|b| !b.is_ascii_whitespace()).collect();
    let body: Vec<u8> = text.iter().copied().take_while(|b| *b != b'=').collect();
    if text.len() % 4 != 0 || text.len() - body.len() > 2 || text[body.len()..].iter().any(|b| *b != b'=') {
        return Err(bad());
    }
    let mut out = Vec::new();
    for c in body.chunks(4) {
        let mut n = 0u32;
        for i in 0..4 {
            n = n << 6 | c.get(i).map_or(Some(0), |b| BASE64.iter().position(|x| x == b)).ok_or_else(bad)? as u32;
        }
        out.extend_from_slice(&n.to_be_bytes()[1..c.len()]);
    }
    Ok(String::from_utf8_lossy(&out).into_owned())
}
@@end
@@if use.url_encode

fn url_encode(a: &Args) -> Outcome {
    Ok(a["text"].bytes().map(|b| if b.is_ascii_alphanumeric() || b"-_.~".contains(&b) { (b as char).to_string() } else { format!("%{b:02X}") }).collect())
}
@@end
@@if use.hash_text

fn hash_text(a: &Args) -> Outcome {
    Ok(sha256::hex(&sha256::digest(a["text"].as_bytes())))
}
@@end
@@if use.timestamp

fn timestamp(a: &Args) -> Outcome {
    let v = a["value"].trim();
    if let Ok(t) = v.parse::<i64>() {
        // Civil date from a day count, see howardhinnant.github.io/date_algorithms.html
        let (days, secs) = (t.div_euclid(86400), t.rem_euclid(86400));
        let z = days + 719_468;
        let era = z.div_euclid(146_097);
        let doe = z.rem_euclid(146_097);
        let yoe = (doe - doe / 1460 + doe / 36524 - doe / 146_096) / 365;
        let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
        let mp = (5 * doy + 2) / 153;
        let (d, m) = (doy - (153 * mp + 2) / 5 + 1, if mp < 10 { mp + 3 } else { mp - 9 });
        let y = yoe + era * 400 + i64::from(m <= 2);
        return Ok(format!("{y:04}-{m:02}-{d:02} {:02}:{:02}:{:02} UTC", secs / 3600, secs / 60 % 60, secs % 60));
    }
    let n: Vec<i64> = v.trim_end_matches(" UTC").split(['-', ' ', ':', 'T']).map(str::parse).collect::<Result<_, _>>().unwrap_or_default();
    if n.len() < 3 || !(1..=12).contains(&n[1]) || !(1..=31).contains(&n[2]) {
        return Err("Use Unix seconds or YYYY-MM-DD HH:MM:SS.".into());
    }
    let y = n[0] - i64::from(n[1] <= 2);
    let era = y.div_euclid(400);
    let yoe = y.rem_euclid(400);
    let doy = (153 * (n[1] + if n[1] > 2 { -3 } else { 9 }) + 2) / 5 + n[2] - 1;
    let days = era * 146_097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719_468;
    let part = |i: usize| n.get(i).copied().unwrap_or(0);
    Ok((days * 86400 + part(3) * 3600 + part(4) * 60 + part(5)).to_string())
}
@@end
@@if use.csv_stats

fn csv_stats(a: &Args) -> Outcome {
    let (head, rows) = table(&a["text"])?;
    let mut out = vec!["column\tfilled\tempty\tmin\tmax\tmean".to_string()];
    for (i, name) in head.iter().enumerate() {
        let cells: Vec<&String> = rows.iter().map(|r| &r[i]).filter(|c| !c.is_empty()).collect();
        let numbers: Vec<f64> = cells.iter().filter_map(|c| number(c)).collect();
        let (low, high, mean) = if !cells.is_empty() && numbers.len() == cells.len() {
            let mean = numbers.iter().sum::<f64>() / numbers.len() as f64;
            let digits = (3 - mean.abs().log10().floor().max(-6.0) as i32).clamp(0, 9) as usize; // four significant digits
            let mean = format!("{mean:.digits$}");
            let mean = if mean.contains('.') { mean.trim_end_matches('0').trim_end_matches('.').to_string() } else { mean };
            (numbers.iter().copied().fold(f64::INFINITY, f64::min).to_string(), numbers.iter().copied().fold(f64::NEG_INFINITY, f64::max).to_string(), mean)
        } else {
            (cells.iter().min().map(ToString::to_string).unwrap_or_default(), cells.iter().max().map(ToString::to_string).unwrap_or_default(), "-".to_string())
        };
        out.push(format!("{name}\t{}\t{}\t{low}\t{high}\t{mean}", cells.len(), rows.len() - cells.len()));
    }
    out.push(format!("{} rows", rows.len()));
    Ok(out.join("\n"))
}
@@end
@@if use.csv_filter

fn csv_filter(a: &Args) -> Outcome {
    let (head, rows) = table(&a["text"])?;
    let (i, text) = (column(&head, &a["column"])?, a["contains"].to_lowercase());
    Ok(write_csv(std::iter::once(&head).chain(rows.iter().filter(|r| r[i].to_lowercase().contains(&text)))))
}
@@end
@@if use.csv_sort

fn csv_sort(a: &Args) -> Outcome {
    use std::cmp::Ordering;
    let (head, mut rows) = table(&a["text"])?;
    let i = column(&head, &a["column"])?;
    // Numbers first, in numeric order, then text.
    rows.sort_by(|x, y| {
        let order = match (number(&x[i]), number(&y[i])) {
            (Some(m), Some(n)) => m.total_cmp(&n),
            (Some(_), None) => Ordering::Less,
            (None, Some(_)) => Ordering::Greater,
            _ => x[i].to_lowercase().cmp(&y[i].to_lowercase()),
        };
        if a["order"] == "desc" { order.reverse() } else { order }
    });
    Ok(write_csv(std::iter::once(&head).chain(&rows)))
}
@@end
@@if use.system_info

fn system_info(_: &Args) -> Outcome {
    let host = std::fs::read_to_string("/etc/hostname").ok().or_else(|| std::process::Command::new("hostname").output().ok().map(|o| String::from_utf8_lossy(&o.stdout).into_owned())).unwrap_or_default();
    Ok(format!(
        "System\t{}\nMachine\t{}\nProcessors\t{}\nHost\t{}\nRuntime\tnative, built with Rust\nFolder\t{}",
        std::env::consts::OS,
        std::env::consts::ARCH,
        std::thread::available_parallelism().map_or(1, usize::from),
        host.trim(),
        std::env::current_dir().unwrap_or_default().display()
    ))
}
@@end
@@if need.notes

fn notes_file() -> PathBuf {
    home().join(".@@{app.slug}-notes.txt")
}

fn notes() -> Vec<String> {
    std::fs::read_to_string(notes_file()).unwrap_or_default().lines().filter(|l| !l.is_empty()).map(String::from).collect()
}
@@end
@@if use.note_add || use.note_remove

fn save_notes(notes: &[String]) -> Result<(), String> {
    std::fs::write(notes_file(), notes.iter().map(|n| format!("{n}\n")).collect::<String>()).map_err(|e| e.to_string())
}
@@end
@@if use.note_add

fn note_add(a: &Args) -> Outcome {
    let text = a["text"].split_whitespace().collect::<Vec<_>>().join(" ");
    if text.is_empty() {
        return Err("The note is empty.".into());
    }
    let mut all = notes();
    all.push(text);
    save_notes(&all)?;
    Ok(format!("Saved as note {}.", all.len()))
}
@@end
@@if use.note_list

fn note_list(_: &Args) -> Outcome {
    let all: Vec<String> = notes().iter().enumerate().map(|(i, n)| format!("{}\t{n}", i + 1)).collect();
    Ok(if all.is_empty() { "No notes yet.".into() } else { all.join("\n") })
}
@@end
@@if use.note_remove

fn note_remove(a: &Args) -> Outcome {
    let mut all = notes();
    let i: usize = a["number"].trim().parse().unwrap_or(0);
    if i < 1 || i > all.len() {
        return Err(format!("There is no note {}.", a["number"]));
    }
    let gone = all.remove(i - 1);
    save_notes(&all)?;
    Ok(format!("Removed: {gone}"))
}
@@end
@@for c in cmds
@@if c.custom

/// @@{c.help|comment}
fn @@{c.id}(@@{?!c.params:_}@@{?c.params:a}: &Args) -> Outcome {
    // Your code goes here. As a start it fills the text below with the values entered.
    let out = String::from("@@{c.template|json}");
@@for p in c.params
    let out = out.replace("{@@{p.name}}", &a["@@{p.name}"]);
@@end
    Ok(out)
}
@@end
@@end
