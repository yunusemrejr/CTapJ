// Page logic: collects the fields of the current screen and passes them to the app.
"use strict";
const sections = [...document.querySelectorAll("section")];
const tabs = [...document.querySelectorAll("[data-goto]")];

function show(id) {
  if (!sections.some((s) => s.id === id)) return;
  for (const s of sections) s.hidden = s.id !== id;
  for (const t of tabs) t.classList.toggle("on", t.dataset.goto === id);
}
for (const t of tabs) t.addEventListener("click", () => show(t.dataset.goto));
show(sections[0].id);

const actions = {
  async run(screen, id) {
    const args = {}, out = screen.querySelector("[name=output]");
    for (const f of screen.querySelectorAll("[name]")) if (f !== out) args[f.name] = f.type === "checkbox" ? (f.checked ? "yes" : "no") : f.value;
    if (out) out.value = "Working...";
    const text = await window.desktop.run(id, args);
    if (out) out.value = text; else alert(text);
  },
  async open(screen, name) { const text = await window.desktop.open(), f = screen.querySelector(`[name="${name}"]`); if (text !== null && f) f.value = text; },
  async save(screen, name) { await window.desktop.save(screen.querySelector(`[name="${name}"]`)?.value ?? ""); },
  async copy(screen, name) { await window.desktop.copy(screen.querySelector(`[name="${name}"]`)?.value ?? ""); },
  async clear(screen) { for (const f of screen.querySelectorAll("[name]")) if (f.type === "checkbox") f.checked = false; else if (f.tagName !== "SELECT") f.value = ""; },
  async goto(_screen, id) { show(id); },
  async about() { await window.desktop.about(); },
  async quit() { await window.desktop.quit(); },
};
document.addEventListener("click", async (e) => {
  const b = e.target.closest("[data-action]");
  if (!b || !actions[b.dataset.action]) return;
  b.disabled = true;
  try { await actions[b.dataset.action](b.closest("section"), b.dataset.arg); } finally { b.disabled = false; }
});
