//! Desktop window built with egui. Every control sits at the position chosen in the
//! designer; controls that stretch keep their distance to the right or bottom edge.

@@if cmds
use std::collections::HashMap;
@@end
use std::sync::mpsc::{channel, Receiver, Sender};

use eframe::egui::{self, Color32, FontId, Pos2, Rect, RichText, Stroke, Vec2};

use crate::{AUTHOR, NAME, VERSION};

const WIDTH: f32 = @@{win.w}.0;
const HEIGHT: f32 = @@{win.h}.0;
const SIDE: f32 = @@{win.side}.0;

const fn rgb(v: u32) -> Color32 {
    Color32::from_rgb((v >> 16) as u8, (v >> 8) as u8, v as u8)
}
const PRIMARY: Color32 = rgb(0x@@{brand.primary_hex});
const ON_PRIMARY: Color32 = rgb(0x@@{brand.on_primary_hex});
const BG: Color32 = rgb(0x@@{brand.bg_hex});
const SURFACE: Color32 = rgb(0x@@{brand.surface_hex});
const LINE: Color32 = rgb(0x@@{brand.line_hex});
const TEXT: Color32 = rgb(0x@@{brand.fg_hex});
const MUTED: Color32 = rgb(0x@@{brand.muted_hex});

struct Control {
    kind: &'static str,
    name: &'static str,
    text: &'static str,
    value: &'static str,
    action: &'static str,
    arg: &'static str,
    x: f32,
    y: f32,
    w: f32,
    h: f32,
    grow_w: bool,
    grow_h: bool,
    options: &'static [&'static str],
}

struct Screen {
    id: &'static str,
    title: &'static str,
    controls: &'static [Control],
}

const SCREENS: &[Screen] = &[
@@for p in pages
    Screen {
        id: "@@{p.slug}",
        title: "@@{p.title|json}",
        controls: &[
@@for b in p.blocks
            Control { kind: "@@{b.type}", name: "@@{b.name}", text: "@@{b.title|json}", value: "@@{b.init|json}", action: "@@{b.action}", arg: "@@{b.arg}", x: @@{b.x}.0, y: @@{b.y}.0, w: @@{b.w}.0, h: @@{b.h}.0, grow_w: @@{?b.gw:true}@@{?!b.gw:false}, grow_h: @@{?b.gh:true}@@{?!b.gh:false}, options: &[@@{b.option_list}] },
@@end
        ],
    },
@@end
];

struct App {
    screen: usize,
    fields: Vec<Vec<String>>, // one text per control, parallel to SCREENS
    results: (Sender<(usize, String)>, Receiver<(usize, String)>),
    message: Option<String>,
}

impl App {
    fn new(cc: &eframe::CreationContext<'_>) -> Self {
        let dark = @@{?brand.dark:true}@@{?!brand.dark:false};
        let mut v = if dark { egui::Visuals::dark() } else { egui::Visuals::light() };
        v.panel_fill = BG;
        v.window_fill = BG;
        v.extreme_bg_color = SURFACE;
        v.override_text_color = Some(TEXT);
        v.selection.bg_fill = PRIMARY;
        v.widgets.inactive.bg_stroke = Stroke::new(1.0_f32, LINE);
        cc.egui_ctx.set_visuals(v);
        let start = |c: &Control| match c.kind {
            "select" => c.options.first().copied().unwrap_or("").to_string(),
            "check" => "no".to_string(),
            _ => c.value.to_string(),
        };
        Self { screen: 0, fields: SCREENS.iter().map(|s| s.controls.iter().map(start).collect()).collect(), results: channel(), message: None }
    }

    fn field(&mut self, name: &str) -> Option<&mut String> {
        let i = SCREENS[self.screen].controls.iter().position(|c| c.name == name)?;
        self.fields[self.screen].get_mut(i)
    }

    /// Runs what a button is bound to: run:ability, open:field, save:field, goto:screen...
    fn act(&mut self, c: &Control, ctx: &egui::Context) {
        match c.action {
@@if cmds
            "run" => {
                let args: HashMap<String, String> = SCREENS[self.screen].controls.iter().zip(&self.fields[self.screen]).filter(|(k, _)| k.name != "output").map(|(k, v)| (k.name.to_string(), v.clone())).collect();
                if let Some(out) = self.field("output") {
                    *out = "Working...".into();
                }
                let (send, ctx, screen, id) = (self.results.0.clone(), ctx.clone(), self.screen, c.arg);
                std::thread::spawn(move || {
                    let text = crate::core::run(id, &args).unwrap_or_else(|e| format!("Error: {e}"));
                    let _ = send.send((screen, text));
                    ctx.request_repaint();
                });
            }
@@end
            "open" => {
                if let Some(text) = rfd::FileDialog::new().pick_file().and_then(|p| std::fs::read(p).ok()) {
                    if let Some(f) = self.field(c.arg) {
                        *f = String::from_utf8_lossy(&text).into_owned();
                    }
                }
            }
            "save" => {
                let text = self.field(c.arg).cloned().unwrap_or_default();
                if let Some(path) = rfd::FileDialog::new().save_file() {
                    if let Err(e) = std::fs::write(path, text) {
                        self.message = Some(e.to_string());
                    }
                }
            }
            "copy" => {
                let text = self.field(c.arg).cloned().unwrap_or_default();
                ctx.copy_text(text);
            }
            "clear" => {
                for (k, f) in SCREENS[self.screen].controls.iter().zip(&mut self.fields[self.screen]) {
                    if k.kind == "input" || k.kind == "area" {
                        f.clear();
                    }
                }
            }
            "goto" => self.screen = SCREENS.iter().position(|s| s.id == c.arg).unwrap_or(self.screen),
            "about" => self.message = Some(format!("{NAME} {VERSION}\n{AUTHOR}")),
            "quit" => ctx.send_viewport_cmd(egui::ViewportCommand::Close),
            _ => {}
        }
    }
}

impl eframe::App for App {
    fn update(&mut self, ctx: &egui::Context, _frame: &mut eframe::Frame) {
        while let Ok((screen, text)) = self.results.1.try_recv() {
            match SCREENS[screen].controls.iter().position(|c| c.name == "output") {
                Some(i) => self.fields[screen][i] = text,
                None => self.message = Some(text),
            }
        }
        if SIDE > 0.0 {
            egui::SidePanel::left("screens").exact_width(SIDE).resizable(false).frame(egui::Frame::new().fill(SURFACE).inner_margin(egui::Margin::same(12))).show(ctx, |ui| {
                ui.label(RichText::new(NAME).size(17.0).strong());
                ui.add_space(12.0);
                for (i, s) in SCREENS.iter().enumerate() {
                    let on = i == self.screen;
                    let label = RichText::new(s.title).color(if on { ON_PRIMARY } else { TEXT });
                    if ui.add_sized([ui.available_width(), 30.0], egui::SelectableLabel::new(on, label)).clicked() {
                        self.screen = i;
                    }
                }
            });
        }
        egui::CentralPanel::default().frame(egui::Frame::new().fill(BG)).show(ctx, |ui| {
            let area = ui.max_rect();
            let screen = self.screen;
            for (i, c) in SCREENS[screen].controls.iter().enumerate() {
                let w = if c.grow_w { (area.width() - (WIDTH - SIDE - c.w)).max(40.0) } else { c.w };
                let h = if c.grow_h { (area.height() - (HEIGHT - c.h)).max(40.0) } else { c.h };
                let place = Rect::from_min_size(area.min + Vec2::new(c.x, c.y), Vec2::new(w, h));
                let left = |size: f32, color: Color32| {
                    ui.painter().text(Pos2::new(place.min.x, place.center().y), egui::Align2::LEFT_CENTER, c.text, FontId::proportional(size), color);
                };
                match c.kind {
                    "heading" => left(24.0, TEXT),
                    "label" => left(14.0, MUTED),
                    "line" => { ui.painter().rect_filled(place, 0.0, LINE); }
                    "panel" => { ui.painter().rect(place, 6.0, SURFACE, Stroke::new(1.0_f32, LINE), egui::StrokeKind::Inside); }
                    "input" => { ui.put(place, egui::TextEdit::singleline(&mut self.fields[screen][i]).vertical_align(egui::Align::Center)); }
                    "area" => {
                        let mut inner = ui.new_child(egui::UiBuilder::new().max_rect(place).id_salt(c.name));
                        egui::ScrollArea::both().id_salt((screen, i)).show(&mut inner, |ui| {
                            ui.add_sized(ui.available_size(), egui::TextEdit::multiline(&mut self.fields[screen][i]).code_editor());
                        });
                    }
                    "select" => {
                        let mut inner = ui.new_child(egui::UiBuilder::new().max_rect(place).id_salt(c.name));
                        let field = &mut self.fields[screen][i];
                        egui::ComboBox::from_id_salt((screen, i)).width(w).selected_text(field.clone()).show_ui(&mut inner, |ui| {
                            for o in c.options {
                                ui.selectable_value(field, o.to_string(), *o);
                            }
                        });
                    }
                    "check" => {
                        let mut on = self.fields[screen][i] == "yes";
                        if ui.put(place, egui::Checkbox::new(&mut on, c.text)).changed() {
                            self.fields[screen][i] = if on { "yes" } else { "no" }.into();
                        }
                    }
                    "button" => {
                        let main = c.value == "brand";
                        let label = RichText::new(c.text).color(if main { ON_PRIMARY } else { TEXT });
                        if ui.put(place, egui::Button::new(label).fill(if main { PRIMARY } else { SURFACE })).clicked() {
                            self.act(c, ctx);
                        }
                    }
                    _ => { ui.painter().circle_filled(place.center(), place.height() / 2.0, PRIMARY); }
                }
            }
        });
        if let Some(text) = self.message.clone() {
            egui::Window::new(NAME).collapsible(false).resizable(false).show(ctx, |ui| {
                ui.label(text);
                if ui.button("Close").clicked() {
                    self.message = None;
                }
            });
        }
    }
}

pub fn run() -> u8 {
    let icon = eframe::icon_data::from_png_bytes(include_bytes!("../icon.png")).unwrap_or_default();
    let options = eframe::NativeOptions { viewport: egui::ViewportBuilder::default().with_inner_size([WIDTH, HEIGHT]).with_min_inner_size([520.0, 360.0]).with_icon(icon), ..Default::default() };
    match eframe::run_native(NAME, options, Box::new(|cc| Ok(Box::new(App::new(cc))))) {
        Ok(()) => 0,
        Err(e) => {
            eprintln!("The window could not be opened: {e}");
            1
        }
    }
}
