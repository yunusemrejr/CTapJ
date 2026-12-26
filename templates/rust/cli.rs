//! Command line interface: `<command> [values in order] [--name value]`.

use std::io::{IsTerminal, Read, Write};

use crate::core::{run as execute, Args, Command, COMMANDS};
use crate::{config, AUTHOR, NAME, TAGLINE, VERSION};

const PROG: &str = "@@{app.slug}";

fn paint(text: &str, code: &str) -> String {
    if std::io::stdout().is_terminal() && config::get("color", "auto") != "off" {
        return format!("\x1b[{code}m{text}\x1b[0m");
    }
    text.to_string()
}

fn usage() -> String {
    let width = COMMANDS.iter().map(|c| c.name.len()).max().unwrap_or(0) + 2;
    let list: String = COMMANDS.iter().map(|c| format!("  {}{}\n", paint(&format!("{:width$}", c.name), "1"), c.help)).collect();
    format!(
        "{} {VERSION}\n{TAGLINE}\n\nUsage: {PROG} <command> [values] [--option value]\n\nCommands:\n{list}\nRun '{PROG} <command> --help' for the options of a command.\nLong text can come from a file (@name.txt) or from standard input (-).",
        paint(NAME, "1;38;2;@@{brand.primary_rgb}")
    )
}

fn command_help(c: &Command) -> String {
    let mut out = format!("{}: {}", paint(c.name, "1"), c.help);
    if !c.params.is_empty() {
        out += "\n\nOptions:";
    }
    for p in c.params {
        out += &format!("\n  --{:<12} {}", p.name, p.label);
        match p.kind {
            "choice" => out += &format!(" one of {}", p.choices.join(", ")),
            "yesno" => out += " (yes or no)",
            _ => {}
        }
        if !p.default.is_empty() {
            out += &format!(" [default: {}]", p.default);
        }
    }
    out
}

fn stdin() -> Result<String, String> {
    let mut text = Vec::new();
    std::io::stdin().read_to_end(&mut text).map_err(|e| e.to_string())?;
    Ok(String::from_utf8_lossy(&text).into_owned())
}

/// Resolves "-" (standard input) and "@file" for long text parameters.
fn long_value(value: String) -> Result<String, String> {
    match value.strip_prefix('@') {
        _ if value == "-" => stdin(),
        Some(name) => std::fs::read_to_string(name).map_err(|e| format!("Cannot read {name}: {e}")),
        None => Ok(value),
    }
}

/// Reads the command line. Err holds the exit code and the message.
fn parse(c: &Command, rest: &[String]) -> Result<Option<Args>, (u8, String)> {
    let mut args = Args::new();
    let mut words = rest.iter().peekable();
    while let Some(word) = words.next() {
        if word == "-h" || word == "--help" {
            return Ok(None);
        }
        let (param, value) = match word.strip_prefix("--").filter(|w| !w.is_empty()) {
            Some(option) => {
                let (name, given) = option.split_once('=').map_or((option, None), |(n, v)| (n, Some(v.to_string())));
                let name = name.replace('-', "_");
                let p = c.params.iter().find(|p| p.name == name).ok_or((2, format!("Unknown option: --{name}")))?;
                let flag = p.kind == "yesno" && !words.peek().is_some_and(|w| *w == "yes" || *w == "no");
                (p, given.unwrap_or_else(|| if flag { "yes".into() } else { words.next().cloned().unwrap_or_default() }))
            }
            None => (c.params.iter().find(|p| !args.contains_key(p.name)).ok_or((2, format!("Too many values: {word}")))?, word.clone()),
        };
        let value = if param.kind == "long" { long_value(value).map_err(|e| (1, e))? } else { value };
        args.insert(param.name.into(), value);
    }
    // Piped input feeds the first parameter when it is a long one and was not given.
    if let Some(p) = c.params.first().filter(|p| p.kind == "long" && !args.contains_key(p.name)) {
        if !std::io::stdin().is_terminal() {
            args.insert(p.name.into(), stdin().map_err(|e| (1, e))?);
        }
    }
    Ok(Some(args))
}

pub fn run(argv: Vec<String>) -> u8 {
    let first = argv.first().map_or("--help", String::as_str);
    if ["-h", "--help", "help"].contains(&first) {
        println!("{}", usage());
        return 0;
    }
    if ["-v", "--version"].contains(&first) {
        println!("{NAME} {VERSION}\n{AUTHOR}");
        return 0;
    }
    let Some(c) = COMMANDS.iter().find(|c| c.name == first || c.id == first) else {
        eprintln!("Unknown command: {first}. Run '{PROG} --help' to see all commands.");
        return 2;
    };
    match parse(c, &argv[1..]) {
        Err((code, message)) => {
            eprintln!("{message}");
            code
        }
        Ok(None) => {
            println!("{}", command_help(c));
            0
        }
        Ok(Some(args)) => match execute(c.id, &args) {
            Ok(out) => {
                // Writing can fail when the reader closes the pipe, as in "... | head"
                let _ = std::io::stdout().write_all(format!("{}\n", out.strip_suffix('\n').unwrap_or(&out)).as_bytes());
                0
            }
            Err(e) => {
                eprintln!("{}{e}", paint("Error: ", "1;31"));
                1
            }
        },
    }
}
