//! Settings from @@{cfg.file}, overridable with environment variables (port -> APP_PORT).
//! The reader understands flat JSON, YAML, TOML, INI and .env files, so the format can
//! change without new crates.

use std::collections::HashMap;
use std::path::PathBuf;
use std::sync::OnceLock;

/// The project folder: where @@{cfg.file} lives.
pub fn root() -> &'static PathBuf {
    static ROOT: OnceLock<PathBuf> = OnceLock::new();
    ROOT.get_or_init(|| {
        let exe = std::env::current_exe().unwrap_or_default();
        exe.ancestors().skip(1).take(4).map(PathBuf::from).find(|d| d.join("@@{cfg.file}").is_file()).unwrap_or_else(|| PathBuf::from("."))
    })
}
@@if auth || data && !db.server

/// Where records and keys are stored.
pub fn data() -> PathBuf {
    std::env::var_os("APP_DATA_DIR").map_or_else(|| root().join("data"), PathBuf::from)
}
@@end

fn parse(text: &str) -> HashMap<String, String> {
    let bare = |s: &str| s.trim().trim_matches(|c| c == '"' || c == '\'').to_string();
    text.lines()
        .map(|l| l.trim().trim_end_matches(','))
        .filter(|l| !l.is_empty() && !l.starts_with(['{', '}', '[', '#', ';', '/']))
        .filter_map(|l| l.split_once(['=', ':']))
        .map(|(k, v)| (bare(k).to_lowercase(), bare(v)))
        .collect()
}

pub fn get(key: &str, fallback: &str) -> String {
    static VALUES: OnceLock<HashMap<String, String>> = OnceLock::new();
    let values = VALUES.get_or_init(|| parse(&std::fs::read_to_string(root().join("@@{cfg.file}")).unwrap_or_default()));
    std::env::var(format!("APP_{}", key.to_uppercase())).ok().or_else(|| values.get(key).cloned()).unwrap_or_else(|| fallback.to_string())
}
