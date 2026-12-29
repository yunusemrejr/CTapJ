// @@{app.name|comment} - browser code. No framework, no build step.
// Pages are plain HTML; elements with data-* attributes come alive here.
"use strict";

const $ = (sel, root = document) => root.querySelector(sel);
const $$ = (sel, root = document) => [...root.querySelectorAll(sel)];

/** Builds an element. Text is always inserted as text, so user content cannot inject HTML. */
function el(tag, props = {}, ...children) {
  const node = Object.assign(document.createElement(tag), props);
  node.append(...children.filter((c) => c !== null && c !== undefined));
  return node;
}

/** Calls the JSON API. Throws an Error with a readable message when something fails. */
async function api(path, method = "GET", body) {
  const res = await fetch("/api/" + path, {
    method,
    headers: { "Content-Type": "application/json" },
    body: body === undefined ? undefined : JSON.stringify(body),
  }).catch(() => { throw new Error("The server cannot be reached. Check that it is running."); });
  const data = await res.json().catch(() => ({}));
  if (!res.ok) throw new Error(data.error || "Something went wrong (" + res.status + ").");
  return data;
}

const say = (form, text, ok) => { const s = $(".status", form); if (s) { s.textContent = text; s.className = "status " + (ok ? "good" : "bad"); } };
const when = (t) => new Date(t * 1000).toLocaleDateString(undefined, { year: "numeric", month: "short", day: "numeric" });

// Collects form values with the right JSON types.
function values(form) {
  const out = {};
  for (const i of $$("[name]", form)) out[i.name] = i.type === "checkbox" ? (form.dataset.tool ? (i.checked ? "yes" : "no") : i.checked) : i.type === "number" ? (i.value === "" ? null : Number(i.value)) : i.value;
  return out;
}
function onSubmit(form, action) {
  form.addEventListener("submit", async (e) => {
    e.preventDefault();
    if (!form.reportValidity()) return;
    const btn = $("button:not([type=button])", form);
    btn.disabled = true;
    say(form, "", true);
    try { await action(values(form)); } catch (err) { say(form, err.message, false); }
    btn.disabled = false;
  });
}

// Navigation
$("[data-menu]")?.addEventListener("click", (e) => { const open = $("nav").classList.toggle("open"); e.currentTarget.setAttribute("aria-expanded", open); });
for (const a of $$("nav a")) if (a.pathname === location.pathname) a.setAttribute("aria-current", "page");
@@if auth

// Accounts
let user = null;
const session = api("me").then((d) => { user = d.user; }).catch(() => {}).then(() => {
  const box = $("[data-session]");
  if (!box) return;
  if (!user) { box.append(el("a", { href: "/login", textContent: "Log in" })); return; }
@@if admin
  if (user.role === "admin") box.append(el("a", { href: "/admin", textContent: "Admin" }));
@@end
  box.append(el("span", { className: "meta", textContent: user.name }), el("button", { className: "btn quiet small", textContent: "Log out", onclick: async () => { await api("logout", "POST", {}); location.href = "/"; } }));
});
for (const form of $$("[data-auth]")) onSubmit(form, async (v) => { await api(form.dataset.auth, "POST", v); location.href = "/"; });
const may = (rule) => rule === "public" || (user && (rule !== "admin" || user.role === "admin"));
const owns = (rec) => user && (user.role === "admin" || (rec.user_id && rec.user_id === user.id));
@@else
const session = Promise.resolve();
const may = (rule) => rule === "public";
const owns = () => @@{?local:true}@@{?!local:false};
@@end
@@if data

// Records: the first text field is the title, the second one the summary
const titleOf = (c, r) => String(r[SCHEMA[c].fields[0]?.name] ?? "").slice(0, 140) || "Untitled";
const show = (f, v) => f.type === "bool" ? (v ? "Yes" : "No") : f.type === "url" && /^https?:/.test(v) ? el("a", { href: v, textContent: v, rel: "noopener" }) : String(v ?? "");

for (const box of $$("[data-list]")) {
  const c = box.dataset.list, search = $("input", box), out = $(".records", box), pager = $(".pager", box);
  let page = 1, timer;
  const load = async () => {
    try {
      const d = await api(`c/${c}?page=${page}&q=${encodeURIComponent(search.value)}`);
      out.replaceChildren(...d.items.map((r) => {
        const rest = SCHEMA[c].fields.slice(1).filter((f) => f.type !== "bool" && r[f.name] !== null && r[f.name] !== "").map((f) => f.type === "long" ? String(r[f.name]).slice(0, 160) : r[f.name]).slice(0, 3).join(" · ");
        return el("a", { className: "row", href: `/record?c=${c}&id=${r.id}` }, el("h3", { textContent: titleOf(c, r) }), rest ? el("p", { textContent: rest }) : null, el("span", { className: "meta", textContent: [r.author, when(r.created_at)].filter(Boolean).join(", ") }));
      }));
      if (!d.items.length) out.append(el("p", { className: "empty", textContent: search.value ? "Nothing matches this search." : "Nothing here yet." }));
      const last = Math.max(1, Math.ceil(d.total / d.size));
      pager.replaceChildren(...(last > 1 ? [el("button", { className: "btn quiet small", textContent: "Previous", disabled: page <= 1, onclick: () => { page--; load(); } }), el("span", { className: "meta", textContent: `Page ${page} of ${last}` }), el("button", { className: "btn quiet small", textContent: "Next", disabled: page >= last, onclick: () => { page++; load(); } })] : []));
    } catch (err) { out.replaceChildren(el("p", { className: "empty", textContent: err.message })); }
  };
  search.addEventListener("input", () => { clearTimeout(timer); timer = setTimeout(() => { page = 1; load(); }, 200); });
  box.addEventListener("refresh", load);
  session.then(load);
}
for (const form of $$("[data-form]")) {
  const c = form.dataset.form;
  session.then(() => { if (!may(SCHEMA[c].create)) form.replaceChildren(el("p", { className: "empty" }, "Please ", el("a", { href: "/login", textContent: "log in" }), SCHEMA[c].create === "admin" ? " as an administrator to add something here." : " to add something here.")); });
  onSubmit(form, async (v) => { await api("c/" + c, "POST", v); form.reset(); say(form, "Saved. Thank you!", true); $$(`[data-list="${c}"]`).forEach((b) => b.dispatchEvent(new Event("refresh"))); });
}

/** A form for one collection, used on the record page and in the admin panel. */
function recordForm(c, record, done, parent) {
  const form = el("form", { className: "card-form", noValidate: true });
  for (const f of SCHEMA[c].fields) {
    const v = record ? record[f.name] : null;
    if (f.type === "bool") { form.append(el("label", { className: "check" }, el("input", { type: "checkbox", name: f.name, checked: !!v }), " " + f.label)); continue; }
    const input = f.type === "long" ? el("textarea", { rows: 4 }) : el("input", { type: { number: "number", date: "date", email: "email", url: "url" }[f.type] || "text" });
    if (f.type === "number") input.step = "any";
    input.name = f.name; input.required = f.required; input.value = v ?? "";
    form.append(el("label", {}, f.label, input));
  }
  form.append(el("p", { className: "status" }), el("button", { className: "btn", textContent: record ? "Save changes" : "Add" }));
  onSubmit(form, async (v) => { if (parent) v.parent_id = parent; await api("c/" + c + (record ? "/" + record.id : ""), record ? "PUT" : "POST", v); done(); });
  return form;
}
const remove = async (c, id, done) => { if (confirm("Delete this record? This cannot be undone.")) { try { await api(`c/${c}/${id}`, "DELETE"); done(); } catch (err) { alert(err.message); } } };

const view = $("[data-record]");
if (view) session.then(async () => {
  const q = new URLSearchParams(location.search), c = q.get("c"), id = q.get("id");
  const load = async () => {
    try {
      if (!SCHEMA[c]) throw new Error("This record does not exist.");
      const r = await api(`c/${c}/${encodeURIComponent(id)}`), s = SCHEMA[c];
      document.title = titleOf(c, r);
      view.replaceChildren(el("h1", { textContent: titleOf(c, r) }), el("p", { className: "meta", textContent: [r.author, when(r.created_at)].filter(Boolean).join(", ") }));
      for (const f of s.fields.slice(1)) if (r[f.name] !== null && r[f.name] !== "") view.append(el("div", { className: "field" }, f.type === "long" ? null : el("b", { textContent: f.label }), show(f, r[f.name])));
      if (owns(r)) view.append(el("p", {}, el("button", { className: "btn quiet small", textContent: "Edit", onclick: () => view.replaceChildren(el("h1", { textContent: "Edit" }), recordForm(c, r, load)) }), " ", el("button", { className: "btn quiet small", textContent: "Delete", onclick: () => remove(c, id, () => history.back()) })));
      for (const k of s.children) {
        const box = el("section", {}, el("h2", { textContent: SCHEMA[k].label }));
        view.append(box);
        try {
          const d = await api(`c/${k}?parent=${encodeURIComponent(id)}&size=100`);
          for (const x of d.items.reverse()) box.append(el("div", { className: "child" }, ...SCHEMA[k].fields.map((f) => el("div", { className: "field" }, show(f, x[f.name]))), el("span", { className: "meta", textContent: [x.author, when(x.created_at)].filter(Boolean).join(", ") }), owns(x) ? el("button", { className: "btn quiet small", textContent: "Delete", onclick: () => remove(k, x.id, load) }) : null));
          if (!d.items.length) box.append(el("p", { className: "empty", textContent: "Nothing here yet." }));
        } catch { box.append(el("p", { className: "empty", textContent: "Only the team can see these entries." })); }
        if (may(SCHEMA[k].create)) box.append(recordForm(k, null, load, id));
        else box.append(el("p", {}, el("a", { href: "/login", textContent: "Log in" }), " to add something."));
      }
    } catch (err) { view.replaceChildren(el("h1", { textContent: "Not available" }), el("p", { textContent: err.message })); }
  };
  load();
});
@@if admin

const admin = $("[data-admin]");
if (admin) session.then(() => {
  if (!user || user.role !== "admin") { admin.replaceChildren(el("h1", { textContent: "Admin" }), el("p", {}, "Please ", el("a", { href: "/login", textContent: "log in" }), " with an administrator account. The first account you create is the administrator.")); return; }
  const tabs = el("div", { className: "tabs" }), body = el("div");
  admin.replaceChildren(el("h1", { textContent: "Admin" }), tabs, body);
  const open = async (c) => {
    for (const t of $$("button", tabs)) t.classList.toggle("quiet", t.dataset.c !== c);
    const s = SCHEMA[c], d = await api(`c/${c}?size=100`), again = () => open(c);
    const rows = d.items.map((r) => el("tr", {}, ...s.fields.map((f) => el("td", {}, show(f, f.type === "long" ? String(r[f.name] ?? "").slice(0, 90) : r[f.name]))), el("td", { textContent: when(r.created_at) }), el("td", {}, el("button", { className: "btn quiet small", textContent: "Edit", onclick: () => body.replaceChildren(el("h2", { textContent: "Edit" }), recordForm(c, r, again)) }), " ", el("button", { className: "btn quiet small", textContent: "Delete", onclick: () => remove(c, r.id, again) }))));
    body.replaceChildren(el("div", { className: "table" }, el("table", {}, el("thead", {}, el("tr", {}, ...s.fields.map((f) => el("th", { textContent: f.label })), el("th", { textContent: "Created" }), el("th"))), el("tbody", {}, ...rows))), el("p", { className: "meta", textContent: d.total + (d.total === 1 ? " record" : " records") }), s.parent ? null : el("h2", { textContent: "Add" }), s.parent ? null : recordForm(c, null, again));
  };
  for (const c of Object.keys(SCHEMA)) tabs.append(Object.assign(el("button", { className: "btn quiet small", textContent: SCHEMA[c].label, onclick: () => open(c) }), {}));
  $$("button", tabs).forEach((b, i) => { b.dataset.c = Object.keys(SCHEMA)[i]; });
  if (Object.keys(SCHEMA).length) open(Object.keys(SCHEMA)[0]); else body.append(el("p", { textContent: "This site has no collections yet." }));
});
@@end
@@end
@@if tools

// Tools: run a server-side function and show its text result
for (const form of $$("[data-tool]")) {
  const box = $(".result", form), pre = $(".output", form);
  onSubmit(form, async (v) => {
    try { pre.textContent = (await api("tools/" + form.dataset.tool, "POST", v)).output || "Done."; } catch (err) { pre.textContent = "Error: " + err.message; }
    box.hidden = false;
  });
  $("[data-copy]", form)?.addEventListener("click", async (e) => { await navigator.clipboard.writeText(pre.textContent); e.target.textContent = "Copied"; setTimeout(() => { e.target.textContent = "Copy result"; }, 1500); });
}
@@end
@@if local

if ("serviceWorker" in navigator) navigator.serviceWorker.register("/sw.js").catch(() => {});
@@end
