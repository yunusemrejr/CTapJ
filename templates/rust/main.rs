//! @@{app.name|comment}: @@{app.tagline|comment}
@@if gui && target.win
#![windows_subsystem = "windows"]
@@end

@@if kind.cli
mod cli;
@@end
@@if web || kind.cli
mod config;
@@end
@@if cmds
mod core;
@@end
@@if gui
mod gui;
@@end
@@if web || need.json
mod json;
@@end
@@if web
mod server;
@@end
@@if auth || need.sha
mod sha256;
@@end
@@if data
mod store;
@@end
@@if kind.tui
mod tui;
@@end

pub const NAME: &str = "@@{app.name|json}";
@@if term
pub const TAGLINE: &str = "@@{app.tagline|json}";
@@end
@@if !kind.tui
pub const VERSION: &str = "@@{app.version|json}";
@@end
@@if kind.cli || gui
pub const AUTHOR: &str = "@@{app.author|json}";
@@end

fn main() -> std::process::ExitCode {
@@if kind.cli
    std::process::ExitCode::from(cli::run(std::env::args().skip(1).collect()))
@@elif kind.tui
    std::process::ExitCode::from(tui::run())
@@elif gui
    std::process::ExitCode::from(gui::run())
@@else
    std::process::ExitCode::from(server::run())
@@end
}
