//! Full-screen terminal interface. Uses ANSI escape codes and the system's stty command.

use std::io::{BufRead, Read, Write};
use std::process::{Command, Stdio};
use std::sync::mpsc::{channel, Receiver};
use std::time::Duration;

use crate::core::{run as execute, Args, COMMANDS};
use crate::{NAME, TAGLINE};

const BAR: &str = "\x1b[48;2;@@{brand.primary_rgb}m\x1b[38;2;@@{brand.on_primary_rgb}m";
const PICK: &str = "\x1b[1;38;2;@@{brand.accent_rgb}m";
const DIM: &str = "\x1b[2m";
const BOLD: &str = "\x1b[1m";
const OFF: &str = "\x1b[0m";
const MENU: usize = 28;

fn stty(args: &[&str]) -> Option<String> {
    let out = Command::new("stty").args(args).stdin(Stdio::inherit()).stderr(Stdio::null()).output().ok()?;
    out.status.success().then(|| String::from_utf8_lossy(&out.stdout).trim().to_string())
}

fn pad(s: &str, n: usize) -> String {
    let cut: String = s.chars().take(n).collect();
    let used = cut.chars().count();
    cut + &" ".repeat(n - used)
}

struct Screen {
    pick: usize,
    top: usize,
    cols: usize,
    rows: usize,
    out: Vec<String>,
    on_output: bool,
    prompt: String,
    bytes: Receiver<u8>,
}

impl Screen {
    /// Waits for a key. A lone Esc is told apart from an arrow key by time.
    fn key(&self) -> String {
        let Ok(b) = self.bytes.recv() else { return "quit".into() };
        match b {
            3 | 4 => return "quit".into(),
            b'\r' | b'\n' => return "enter".into(),
            b'\t' => return "tab".into(),
            8 | 127 => return "back".into(),
            27 => {
                let mut seq = String::new();
                while let Ok(c) = self.bytes.recv_timeout(Duration::from_millis(40)) {
                    seq.push(c as char);
                    if seq.len() > 1 && (c.is_ascii_alphabetic() || c == b'~') || seq.len() > 7 {
                        break;
                    }
                }
                return match seq.as_str() { "" => "esc", "[A" | "OA" => "up", "[B" | "OB" => "down", "[5~" => "pgup", "[6~" => "pgdn", _ => "" }.into();
            }
            _ => {}
        }
        let mut buf = vec![b];
        while std::str::from_utf8(&buf).is_err() && buf.len() < 4 {
            buf.push(self.bytes.recv().unwrap_or(b'?'));
        }
        String::from_utf8_lossy(&buf).into_owned()
    }

    fn draw(&mut self) {
        if let Some((r, c)) = stty(&["size"]).as_deref().and_then(|s| s.split_once(' ')) {
            self.rows = r.parse().unwrap_or(24).max(8);
            self.cols = c.parse().unwrap_or(80).max(40);
        }
        let (body, right) = (self.rows - 3, (self.cols - MENU - 3).max(10));
        let c = &COMMANDS[self.pick];
        let fit = |s: &str| s.chars().take(right).collect::<String>();
        let mut detail = vec![format!("{BOLD}{}{OFF}", c.title), format!("{DIM}{}{OFF}", fit(c.help)), String::new()];
        if self.out.is_empty() {
            detail.push("Press Enter to start.".into());
        }
        detail.extend(self.out.iter().skip(self.top).map(|l| fit(l)));
        let first = (self.pick + 1).saturating_sub(body);
        let mut b = format!("\x1b[H{BAR}{}{OFF}", pad(&format!(" {NAME}  {TAGLINE}"), self.cols));
        for y in 0..body {
            let on = first + y == self.pick;
            let left = COMMANDS.get(first + y).map(|c| format!("{} {}", if on { ">" } else { " " }, c.title)).unwrap_or_default();
            b += &format!("\r\n{}{}{OFF}{DIM} | {OFF}{}\x1b[K", if on { PICK } else { "" }, pad(&left, MENU), detail.get(y).map_or("", String::as_str));
        }
        let keys = if self.on_output { "Up/Down scroll   Esc back to the menu   q quit" } else { "Up/Down choose   Enter run   Tab result   q quit" };
        let foot = if self.prompt.is_empty() { format!("{DIM}{keys}{OFF}") } else { self.prompt.clone() };
        b += &format!("\r\n{DIM}{}{OFF}\r\n{foot}\x1b[K", "-".repeat(self.cols));
        let mut out = std::io::stdout().lock();
        let _ = out.write_all(b.as_bytes()).and_then(|()| out.flush());
    }

    fn ask(&mut self, label: &str, default: &str) -> Option<String> {
        let mut text = default.to_string();
        loop {
            let room = self.cols.saturating_sub(label.len() + 4).max(8);
            let shown: String = text.chars().skip(text.chars().count().saturating_sub(room)).collect();
            self.prompt = format!("{PICK}{label}:{OFF} {shown}\x1b[7m \x1b[0m");
            self.draw();
            match self.key().as_str() {
                "enter" => return Some(text),
                "esc" | "quit" => return None,
                "back" => { text.pop(); }
                key if key.chars().count() == 1 => text += key,
                _ => {}
            }
        }
    }

    fn start(&mut self) {
        let (c, mut args) = (&COMMANDS[self.pick], Args::new());
        for p in c.params {
            let hint = match p.kind { "choice" => format!(" ({})", p.choices.join("/")), "yesno" => " (yes/no)".into(), "long" => " (or @file)".into(), _ => String::new() };
            let answer = self.ask(&format!("{}{hint}", p.label), p.default);
            self.prompt.clear();
            let Some(mut value) = answer else { return };
            if p.kind == "long" {
                value = match value.strip_prefix('@').map(std::fs::read_to_string) {
                    Some(Ok(text)) => text,
                    Some(Err(e)) => {
                        self.out = vec![format!("Cannot read {}: {e}", &value[1..])];
                        return;
                    }
                    None => value.replace("\\n", "\n"),
                };
            }
            args.insert(p.name.into(), value);
        }
        self.prompt = "Working...".into();
        self.draw();
        let text = execute(c.id, &args).unwrap_or_else(|e| format!("Error: {e}"));
        self.out = text.replace('\t', "    ").lines().map(String::from).collect();
        self.prompt.clear();
        self.top = 0;
        self.on_output = true;
    }

    fn walk(&mut self) {
        loop {
            self.draw();
            let page = self.rows as isize - 6;
            let step = match self.key().as_str() {
                "quit" | "q" => return,
                "esc" => { self.on_output = false; 0 }
                "tab" => { self.on_output = !self.on_output && !self.out.is_empty(); 0 }
                "enter" => { self.start(); 0 }
                "up" | "k" => -1,
                "down" | "j" => 1,
                "pgup" => -page,
                "pgdn" => page,
                _ => 0,
            };
            let clamp = |at: usize, last: isize| (at as isize + step).min(last).max(0) as usize;
            if self.on_output {
                self.top = clamp(self.top, self.out.len() as isize - page);
            } else if step != 0 {
                self.pick = clamp(self.pick, COMMANDS.len() as isize - 1);
                self.out.clear();
                self.top = 0;
            }
        }
    }
}

pub fn run() -> u8 {
    let Some(saved) = stty(&["-g"]) else { return plain() };
    if stty(&["raw", "-echo"]).is_none() {
        return plain();
    }
    let (send, bytes) = channel();
    std::thread::spawn(move || {
        for b in std::io::stdin().lock().bytes().map_while(Result::ok) {
            if send.send(b).is_err() {
                return;
            }
        }
    });
    print!("\x1b[?1049h\x1b[?25l\x1b[2J");
    Screen { pick: 0, top: 0, cols: 80, rows: 24, out: Vec::new(), on_output: false, prompt: String::new(), bytes }.walk();
    stty(&[&saved]);
    print!("\x1b[?25h\x1b[?1049l");
    let _ = std::io::stdout().flush();
    0
}

/// A numbered menu for terminals without stty, like the Windows console.
fn plain() -> u8 {
    let mut lines = std::io::stdin().lock().lines().map_while(Result::ok);
    loop {
        println!("\n{NAME}");
        for (i, c) in COMMANDS.iter().enumerate() {
            println!("{:3}  {}", i + 1, c.title);
        }
        print!("Number, or q to quit: ");
        let _ = std::io::stdout().flush();
        let Some(line) = lines.next().filter(|l| l.trim() != "q") else { return 0 };
        let Some(c) = line.trim().parse::<usize>().ok().and_then(|n| COMMANDS.get(n.wrapping_sub(1))) else { continue };
        let mut args = Args::new();
        for p in c.params {
            print!("{} [{}]: ", p.label, p.default);
            let _ = std::io::stdout().flush();
            if let Some(v) = lines.next().filter(|v| !v.is_empty()) {
                args.insert(p.name.into(), v.replace("\\n", "\n"));
            }
        }
        println!("{}", execute(c.id, &args).unwrap_or_else(|e| format!("Error: {e}")));
    }
}
