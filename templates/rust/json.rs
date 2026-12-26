//! A small JSON reader and writer. Objects keep their order and numbers keep their exact
//! text, so nothing is rounded or reordered on the way through.

#[derive(Clone, Debug, PartialEq)]
pub enum Value {
    Null,
    Bool(bool),
    Num(String),
    Str(String),
    Arr(Vec<Value>),
    Obj(Vec<(String, Value)>),
}

struct Parser<'a> {
    s: &'a [u8],
    i: usize,
}

/// Reads one JSON value. Errors name the line and column.
pub fn parse(text: &str) -> Result<Value, String> {
    let mut p = Parser { s: text.as_bytes(), i: 0 };
    let v = p.value(0).and_then(|v| if p.peek().is_some() { Err("extra text after the end".into()) } else { Ok(v) });
    v.map_err(|e| {
        let before = &p.s[..p.i.min(p.s.len())];
        let line = before.iter().filter(|b| **b == b'\n').count() + 1;
        let col = before.iter().rev().take_while(|b| **b != b'\n').count() + 1;
        format!("Line {line}, column {col}: {e}")
    })
}

impl Parser<'_> {
    fn peek(&mut self) -> Option<u8> {
        while self.i < self.s.len() && self.s[self.i].is_ascii_whitespace() {
            self.i += 1;
        }
        self.s.get(self.i).copied()
    }

    fn expect(&mut self, c: u8) -> Result<(), String> {
        if self.peek() == Some(c) {
            self.i += 1;
            return Ok(());
        }
        Err(format!("expected {}", c as char))
    }

    fn value(&mut self, depth: usize) -> Result<Value, String> {
        if depth > 200 {
            return Err("nested too deeply".into());
        }
        match self.peek() {
            None => Err("the text ends too early".into()),
            Some(b'{') => {
                self.i += 1;
                let mut out = Vec::new();
                if self.peek() == Some(b'}') {
                    self.i += 1;
                    return Ok(Value::Obj(out));
                }
                loop {
                    if self.peek() != Some(b'"') {
                        return Err("expected a name in double quotes".into());
                    }
                    let key = self.string()?;
                    self.expect(b':')?;
                    out.push((key, self.value(depth + 1)?));
                    if self.peek() == Some(b'}') {
                        self.i += 1;
                        return Ok(Value::Obj(out));
                    }
                    self.expect(b',')?;
                }
            }
            Some(b'[') => {
                self.i += 1;
                let mut out = Vec::new();
                if self.peek() == Some(b']') {
                    self.i += 1;
                    return Ok(Value::Arr(out));
                }
                loop {
                    out.push(self.value(depth + 1)?);
                    if self.peek() == Some(b']') {
                        self.i += 1;
                        return Ok(Value::Arr(out));
                    }
                    self.expect(b',')?;
                }
            }
            Some(b'"') => Ok(Value::Str(self.string()?)),
            Some(_) => {
                for (word, v) in [("true", Value::Bool(true)), ("false", Value::Bool(false)), ("null", Value::Null)] {
                    if self.s[self.i..].starts_with(word.as_bytes()) {
                        self.i += word.len();
                        return Ok(v);
                    }
                }
                let len = self.s[self.i..].iter().take_while(|b| b"+-0123456789.eE".contains(b)).count();
                let raw = String::from_utf8_lossy(&self.s[self.i..self.i + len]).into_owned();
                if !is_number(&raw) {
                    return Err("unexpected text".into());
                }
                self.i += len;
                Ok(Value::Num(raw))
            }
        }
    }

    fn string(&mut self) -> Result<String, String> {
        let mut out = Vec::new();
        self.i += 1;
        while let Some(&c) = self.s.get(self.i) {
            self.i += 1;
            match c {
                b'"' => return String::from_utf8(out).map_err(|_| "this text is not valid UTF-8".into()),
                b'\\' => {
                    let e = self.s.get(self.i).copied().unwrap_or(0);
                    self.i += 1;
                    match e {
                        b'"' | b'\\' | b'/' => out.push(e),
                        b'b' => out.push(8),
                        b'f' => out.push(12),
                        b'n' => out.push(b'\n'),
                        b'r' => out.push(b'\r'),
                        b't' => out.push(b'\t'),
                        b'u' => {
                            let mut code = self.hex()?;
                            if (0xD800..0xDC00).contains(&code) && self.s[self.i..].starts_with(b"\\u") {
                                self.i += 2;
                                code = 0x10000 + ((code - 0xD800) << 10) + self.hex()?.wrapping_sub(0xDC00);
                            }
                            out.extend(char::from_u32(code).unwrap_or('\u{FFFD}').to_string().bytes());
                        }
                        _ => return Err("unknown escape".into()),
                    }
                }
                0..=31 => return Err("line breaks are not allowed inside a string".into()),
                _ => out.push(c),
            }
        }
        Err("this string is never closed".into())
    }

    fn hex(&mut self) -> Result<u32, String> {
        let digits = self.s.get(self.i..self.i + 4).and_then(|d| std::str::from_utf8(d).ok()).ok_or("bad \\u escape")?;
        self.i += 4;
        u32::from_str_radix(digits, 16).map_err(|_| "bad \\u escape".into())
    }
}

/// True for text that JSON accepts as a number. Codes like 007 are not numbers.
pub fn is_number(s: &str) -> bool {
    let t = s.strip_prefix('-').unwrap_or(s);
    let leading_zero = t.len() > 1 && t.starts_with('0') && t.as_bytes()[1].is_ascii_digit();
    t.starts_with(|c: char| c.is_ascii_digit()) && !leading_zero && !t.ends_with('.') && t.bytes().all(|b| b"+-0123456789.eE".contains(&b)) && t.parse::<f64>().is_ok()
}

pub fn quote(s: &str) -> String {
    let mut out = String::with_capacity(s.len() + 2);
    out.push('"');
    for c in s.chars() {
        match c {
            '"' => out.push_str("\\\""),
            '\\' => out.push_str("\\\\"),
            '\n' => out.push_str("\\n"),
            '\r' => out.push_str("\\r"),
            '\t' => out.push_str("\\t"),
            c if (c as u32) < 32 => out.push_str(&format!("\\u{:04x}", c as u32)),
            c => out.push(c),
        }
    }
    out.push('"');
    out
}

impl Value {
    /// Writes the value. An empty indent gives the compact form.
    pub fn write(&self, indent: &str) -> String {
        self.write_at(indent, "")
    }

    fn write_at(&self, indent: &str, pad: &str) -> String {
        let deeper = format!("{pad}{indent}");
        let colon = if indent.is_empty() { ":" } else { ": " };
        let (open, close, parts): (_, _, Vec<String>) = match self {
            Value::Null => return "null".into(),
            Value::Bool(b) => return b.to_string(),
            Value::Num(n) => return n.clone(),
            Value::Str(s) => return quote(s),
            Value::Arr(a) => ('[', ']', a.iter().map(|v| v.write_at(indent, &deeper)).collect()),
            Value::Obj(o) => ('{', '}', o.iter().map(|(k, v)| format!("{}{colon}{}", quote(k), v.write_at(indent, &deeper))).collect()),
        };
        if parts.is_empty() || indent.is_empty() {
            return format!("{open}{}{close}", parts.join(","));
        }
        format!("{open}\n{deeper}{}\n{pad}{close}", parts.join(&format!(",\n{deeper}")))
    }
@@if web

    pub fn get(&self, key: &str) -> Option<&Value> {
        match self {
            Value::Obj(o) => o.iter().find(|(k, _)| k == key).map(|(_, v)| v),
            _ => None,
        }
    }
@@if data

    pub fn set(&mut self, key: &str, value: Value) {
        if let Value::Obj(o) = self {
            match o.iter_mut().find(|(k, _)| k == key) {
                Some(slot) => slot.1 = value,
                None => o.push((key.into(), value)),
            }
        }
    }
@@end

    /// Plain text of a member: "" for missing and null.
    pub fn text(&self, key: &str) -> String {
        match self.get(key) {
            None | Some(Value::Null) => String::new(),
            Some(Value::Str(s)) => s.clone(),
            Some(v) => v.write(""),
        }
    }
@@end
}
@@if web

/// Builds an object: obj(&[("ok", Value::Bool(true))])
pub fn obj(members: &[(&str, Value)]) -> Value {
    Value::Obj(members.iter().map(|(k, v)| (k.to_string(), v.clone())).collect())
}

pub fn str(s: &str) -> Value {
    Value::Str(s.to_string())
}
@@end
