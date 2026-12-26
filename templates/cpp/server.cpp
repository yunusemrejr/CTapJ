// server.cpp - HTTP server: static files from public/ and a JSON API under /api/.
//
// GET    /api/health                      is the server up?
@@if auth
// GET    /api/me                          the signed-in user
// POST   /api/signup, /api/login, /api/logout
@@end
@@if data
// GET    /api/c/<collection>              list: ?q= &page= &size= &parent=
// POST   /api/c/<collection>              create
// GET    /api/c/<collection>/<id>         read   (PUT changes, DELETE deletes)
@@end
@@if tools
// POST   /api/tools/<ability>             run a function from core.cpp
@@end
//
// One thread per request. Everything that touches shared data runs under one lock.
@@if tools
#include "core.hpp"
@@end
#include "json.hpp"
@@if data
#include "store.hpp"
@@end

#include <chrono>
#include <csignal>
#include <iostream>
#include <mutex>
#include <random>
#include <thread>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using Socket = SOCKET;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
using Socket = int;
constexpr int INVALID_SOCKET = -1;
inline void closesocket(int s) { close(s); }
#endif

namespace {
constexpr std::size_t MAX_HEAD = 65536, MAX_BODY = 2000000;

struct Request { std::string method, path, address, body; Args query, headers; Json json{Json::Object}; };
struct Response { int status = 200; std::string type = "application/json; charset=utf-8", cache = "no-store", cookie, body; };

Response answer(const Json &data, int status = 200) { Response r; r.status = status; r.body = data.write(); return r; }
/// Decodes %41 and, inside queries, +. Throws when the encoding is broken.
std::string decode(const std::string &s, bool plus = false) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%') {
            if (i + 2 >= s.size() || !std::isxdigit(static_cast<unsigned char>(s[i + 1])) || !std::isxdigit(static_cast<unsigned char>(s[i + 2]))) throw Problem("Bad address.");
            out += static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16));
            i += 2;
        } else out += s[i] == '+' && plus ? ' ' : s[i];
    }
    return out;
}
@@if data
std::mutex lock;
std::unique_ptr<Store> store;

long long now() { return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }
std::string random_hex(int bytes) {
    static thread_local std::random_device device;          // reads from the operating system's generator
    std::string out;
    for (int i = 0; i < bytes; i++) { const unsigned v = device() & 255; out += "0123456789abcdef"[v >> 4]; out += "0123456789abcdef"[v & 15]; }
    return out;
}
const Json *first(const Store::Page &p) { return p.items.empty() ? nullptr : &p.items[0]; }
bool is_admin(const Json &user) { return user.get("role") == "admin"; }
bool signed_in(const Json &user) { return !user.items.empty(); }
@@end
@@if auth

// ---- accounts ------------------------------------------------------------------------------
constexpr int WEEK = 7 * 24 * 3600;
std::string secret;
std::map<std::string, std::vector<long long>> attempts;

/// Signs session cookies. Created on first start and kept in data/secret.key.
std::string load_secret() {
    const fs::path file = data_dir() / "secret.key";
    if (!fs::exists(file)) {
        write_file(file, random_hex(32));
        fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write);
    }
    return trim(read_file(file));
}
/// HMAC-SHA256 with the two key blocks prepared once, so PBKDF2 stays fast.
class Hmac {
public:
    explicit Hmac(std::string key) {
        if (key.size() > 64) key = Sha256().add(key).raw();
        key.resize(64, '\0');
        std::string a = key, b = key;
        for (char &c : a) c = static_cast<char>(c ^ 0x36);
        for (char &c : b) c = static_cast<char>(c ^ 0x5c);
        inner.add(a);
        outer.add(b);
    }
    std::string operator()(std::string_view data) const { Sha256 i = inner, o = outer; return o.add(i.add(data).raw()).raw(); }

private:
    Sha256 inner, outer;
};
std::string sign(const std::string &body) { return to_hex(Hmac(secret)(body)); }
std::string hash_password(const std::string &password, const std::string &salt) {     // PBKDF2 (RFC 8018)
    const Hmac mac(password);
    std::string u = mac(salt + std::string("\0\0\0\1", 4)), out = u;
    for (int i = 1; i < 600000; i++) { u = mac(u); for (std::size_t k = 0; k < 32; k++) out[k] = static_cast<char>(out[k] ^ u[k]); }
    return salt + "$" + to_hex(out);
}
bool same(const std::string &a, const std::string &b) {        // takes equally long wherever the texts differ
    unsigned char diff = 0;
    for (std::size_t i = 0; i < std::min(a.size(), b.size()); i++) diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return a.size() == b.size() && !diff;
}
std::string cookie(const std::string &id) {                      // an empty id ends the session
    const std::string body = id.empty() ? "" : id + "." + std::to_string(now() + WEEK);
    return "sid=" + (id.empty() ? "" : body + "." + sign(body)) + "; Max-Age=" + std::to_string(id.empty() ? 0 : WEEK) + "; Path=/; HttpOnly; SameSite=Lax" + (config("cookie_secure") == "true" ? "; Secure" : "");
}
Json user_of(const Request &q) {
    const auto found = q.headers.find("cookie");
    for (const auto &c : split(found == q.headers.end() ? "" : found->second, ';')) {
        const std::string one = trim(c);
        const auto parts = split(starts_with(one, "sid=") ? one.substr(4) : "", '.');
        if (parts.size() != 3 || !same(sign(parts[0] + "." + parts[1]), parts[2]) || std::strtoll(parts[1].c_str(), nullptr, 10) < now()) continue;
        const std::lock_guard guard(lock);
        const auto page = store->find("users", {{"id", parts[0]}});
        if (const Json *u = first(page)) return *u;
    }
    return Json(Json::Object);
}
Json public_user(const Json &u) {
    Json out(Json::Object);
    for (const char *k : {"id", "name", "email", "role"}) out.set(k, Json::str(u.get(k)));
    return Json(Json::Object).set("user", signed_in(u) ? out : Json());
}
Json signup(const Json &v) {
    const std::string name = trim(v.get("name")), email = lower(trim(v.get("email"))), password = v.get("password");
    if (name.empty() || name.size() > 80 || email.size() > 200 || !contains(email, "@")) throw Problem("Enter your name and a valid email address.");
    if (utf8_length(password) < 8) throw Problem("Use a password with at least 8 characters.");
    const std::string hash = hash_password(password, random_hex(16));
    const std::lock_guard guard(lock);
    if (store->find("users", {{"email", email}}).total) throw Problem("This email address is already registered.", 409);
    Json u(Json::Object);
    u.set("id", Json::str(random_hex(12))).set("name", Json::str(name)).set("email", Json::str(email)).set("password", Json::str(hash));
    u.set("role", Json::str(store->find("users", {}).total ? "user" : "admin")).set("created_at", Json::num(now()));     // the first account runs the site
    store->insert("users", u);
    return u;
}
Json login(const Json &v, const std::string &address) {
    Json user(Json::Object);
    {
        const std::lock_guard guard(lock);
        auto &recent = attempts[address];
        recent.erase(std::remove_if(recent.begin(), recent.end(), [](long long t) { return t < now() - 900; }), recent.end());
        if (recent.size() >= 10) throw Problem("Too many attempts. Try again in a few minutes.", 429);
        const auto page = store->find("users", {{"email", lower(trim(v.get("email")))}});
        if (const Json *u = first(page)) user = *u;
    }
    const std::string stored = signed_in(user) ? user.get("password") : "x$x";                // unknown accounts take just as long to answer
    if (!same(hash_password(v.get("password"), stored.substr(0, stored.find('$'))), stored)) {
        const std::lock_guard guard(lock);
        attempts[address].push_back(now());
        throw Problem("Email or password is not correct.", 401);
    }
    return user;
}
@@end
@@if data

// ---- records -----------------------------------------------------------------------------------
bool allowed(const std::string &rule, const Json &user, const Json *record = nullptr) {
    if (rule == "public" || is_admin(user)) return true;
    if (rule == "owner") return signed_in(user) && (!record || record->get("user_id") == user.get("id"));
    return rule == "user" && signed_in(user);
}
/// Returns a record the user may read; a child is only as visible as its parent.
Json fetch(const Collection &c, const std::string &id, const Json &user) {
    const auto page = store->find(c.name, {{"id", id}});
    const Json *record = first(page);
    if (!record || !allowed(c.read, user, record)) throw Problem("This record does not exist or is private.", 404);
    if (const Collection *up = collection(c.parent); up && !record->get("parent_id").empty()) fetch(*up, record->get("parent_id"), user);
    return *record;
}
/// Keeps known fields only, checks required ones and converts types.
Json clean(const Collection &c, const Json &v) {
    Json out(Json::Object);
    for (const auto &f : c.fields) {
        const std::string raw = v.get(f.name), value = trim(raw), label = replace_all(f.name, "_", " ");
        if (f.type == "bool") { out.set(f.name, Json::flag(value == "true" || value == "yes" || value == "1")); continue; }
        if (value.empty() && f.required) throw Problem("Fill in: " + label + ".");
        if (f.type == "number") {
            if (!value.empty() && !Json::is_number(value)) throw Problem("This must be a number: " + label + ".");
            out.set(f.name, value.empty() ? Json() : Json(Json::Number, value));
            continue;
        }
        if (f.type == "email" && !value.empty() && !contains(value, "@")) throw Problem("Enter a valid email address.");
        out.set(f.name, Json::str(value.empty() ? "" : raw.substr(0, utf8_prefix(raw, f.type == "long" ? 100000 : 500))));
    }
    return out;
}
Response records(const Request &q, const std::string &name, const std::string &id, const Json &user) {
    const Collection *c = collection(name), *up = c ? collection(c->parent) : nullptr;
    if (!c) throw Problem("Unknown collection.", 404);
    const int denied = signed_in(user) ? 403 : 401;
    const auto query = [&](const char *key) { const auto at = q.query.find(key); return at == q.query.end() ? std::string() : at->second; };
    if (id.empty() && q.method == "GET") {
        Args where;
        const std::string parent = query("parent");
        if (!allowed(c->read, user)) throw Problem("Log in with an account that may see this.", denied);
        if (c->read == "owner" && !is_admin(user)) where["user_id"] = user.get("id");
        if (!parent.empty()) { where["parent_id"] = parent; if (up) fetch(*up, parent, user); }
        else if (up && up->read != "public" && !is_admin(user)) throw Problem("Name the parent record.");
        const long size = std::clamp(query("size").empty() ? 20L : std::strtol(query("size").c_str(), nullptr, 10), 1L, 100L), page = std::clamp(std::strtol(query("page").c_str(), nullptr, 10), 1L, 1000000L);
        const auto found = store->find(c->name, where, query("q"), size, (page - 1) * size);
        Json items(Json::Array);
        for (const auto &r : found.items) items.push(r);
        return answer(Json(Json::Object).set("items", items).set("total", Json::num(found.total)).set("page", Json::num(page)).set("size", Json::num(size)));
    }
    if (id.empty() && q.method == "POST") {
        if (!allowed(c->create, user)) throw Problem("Log in with an account that may add this.", denied);
        const std::string parent = up ? q.json.get("parent_id") : "";
        if (up) fetch(*up, parent, user);
        Json record(Json::Object);
        record.set("id", Json::str(random_hex(12))).set("parent_id", Json::str(parent)).set("user_id", Json::str(user.get("id"))).set("author", Json::str(user.get("name"))).set("created_at", Json::num(now()));
        for (const auto &[k, v] : clean(*c, q.json).items) record.set(k, v);
        store->insert(c->name, record);
        return answer(record, 201);
    }
    Json record = fetch(*c, id, user);
    if (q.method == "GET") return answer(record);
@@if auth
    if (!is_admin(user) && (record.get("user_id").empty() || record.get("user_id") != user.get("id"))) throw Problem("Only the author or an administrator can change this.", denied);
@@elif !local
    if (q.method != "GET") throw Problem("Records cannot be changed here: this site has no accounts.", 403);
@@end
    if (q.method == "PUT") {
        Json merged = record;
        for (const auto &[k, v] : q.json.items) merged.set(k, v);
        const Json values = clean(*c, merged);
        store->update(c->name, id, values);
        for (const auto &[k, v] : values.items) record.set(k, v);
        return answer(record);
    }
    if (q.method == "DELETE") { store->remove(c->name, id); return answer(Json(Json::Object).set("ok", Json::True)); }
    throw Problem("Method not allowed.", 405);
}
@@end

// ---- HTTP ------------------------------------------------------------------------------------------
Response static_file(const std::string &path) {
    static const Args types = {{".html", "text/html; charset=utf-8"}, {".css", "text/css; charset=utf-8"}, {".js", "text/javascript; charset=utf-8"}, {".json", "application/json"}, {".webmanifest", "application/manifest+json"}, {".png", "image/png"}, {".jpg", "image/jpeg"}, {".jpeg", "image/jpeg"}, {".svg", "image/svg+xml"}, {".bmp", "image/bmp"}, {".ico", "image/x-icon"}, {".txt", "text/plain; charset=utf-8"}};
    const fs::path pages = root() / "public";
    fs::path file = pages / (path.back() == '/' ? path.substr(1) + "index.html" : path.substr(1));
    if (!file.has_extension()) file += ".html";
    Response r;
    if (!fs::is_regular_file(file)) { r.status = 404; file = pages / "404.html"; }
    const auto type = types.find(lower(file.extension().string()));
    r.type = type == types.end() ? "application/octet-stream" : type->second;
    r.cache = "no-cache";
    r.body = read_file(file);
    return r;
}
Response api(const Request &q) {
    auto parts = split(q.path.substr(5), '/');
    parts.resize(3);
    const bool post = q.method == "POST";
    if (parts[0] == "health") return answer(Json(Json::Object).set("ok", Json::True).set("name", Json::str(APP_NAME)).set("version", Json::str(APP_VERSION)));
@@if auth
    const Json user = user_of(q);
    if (parts[0] == "me") return answer(public_user(user));
    if (post && (parts[0] == "signup" || parts[0] == "login")) {
        const Json u = parts[0] == "signup" ? signup(q.json) : login(q.json, q.address);
        Response r = answer(public_user(u));
        r.cookie = cookie(u.get("id"));
        return r;
    }
    if (post && parts[0] == "logout") { Response r = answer(Json(Json::Object).set("ok", Json::True)); r.cookie = cookie(""); return r; }
@@elif data
    const Json user(Json::Object);
@@end
@@if data
    if (parts[0] == "c") { const std::lock_guard guard(lock); return records(q, parts[1], parts[2], user); }
@@end
@@if tools
    if (post && parts[0] == "tools") {
        Args args;
        for (const auto &item : q.json.items) args[item.first] = q.json.get(item.first);
        return answer(Json(Json::Object).set("output", Json::str(run(parts[1], args))));
    }
@@end
    (void)post;
    throw Problem("Not found.", 404);
}
Response handle(Request &q) {
    try {
@@if local
        // Only this computer may talk to the app, whatever name it was reached by.
        const std::string host = q.headers["host"].substr(0, q.headers["host"].find(':'));
        if (host != "127.0.0.1" && host != "localhost") throw Problem("This app only answers on this computer.", 403);
@@end
        const auto cut = q.path.find('?');
        if (cut != q.path.npos) for (const auto &pair : split(q.path.substr(cut + 1), '&')) { const auto eq = pair.find('='); if (eq != pair.npos) q.query[decode(pair.substr(0, eq), true)] = decode(pair.substr(eq + 1), true); }
        q.path = decode(q.path.substr(0, cut));
        if (q.path.empty() || q.path[0] != '/' || contains(q.path, "/..") || q.path.find_first_of(std::string("\\\0", 2)) != q.path.npos) throw Problem("Bad address.");
        const bool get = q.method == "GET";
        if (!starts_with(q.path, "/api/")) { if (!get) throw Problem("Method not allowed.", 405); return static_file(q.path); }
        if (!get) {
            // Browsers cannot send this type across sites without asking first: it stops CSRF.
            if (!starts_with(q.headers["content-type"], "application/json")) throw Problem("Send JSON.", 415);
            if (!trim(q.body).empty()) q.json = Json::parse(q.body);
            if (q.json.type != Json::Object) throw Problem("Expected a JSON object.");
        }
        return api(q);
    } catch (const Problem &p) {
        if (p.status == 500) std::cerr << p.what() << std::endl;
        return answer(Json(Json::Object).set("error", Json::str(p.status == 500 ? "Something went wrong on the server." : p.what())), p.status);
    } catch (const std::exception &e) {
        std::cerr << "error: " << e.what() << std::endl;
        return answer(Json(Json::Object).set("error", Json::str("Something went wrong on the server.")), 500);
    }
}
void send_all(Socket s, std::string_view data) {
    while (!data.empty()) {
        const auto n = send(s, data.data(), static_cast<int>(std::min<std::size_t>(data.size(), 1 << 20)), 0);
        if (n <= 0) return;
        data.remove_prefix(static_cast<std::size_t>(n));
    }
}
void serve_one(Socket s, const std::string &address) {
    std::string in;
    const auto receive = [&] { char part[16384]; const auto n = recv(s, part, sizeof part, 0); if (n > 0) in.append(part, static_cast<std::size_t>(n)); return n > 0; };
    std::size_t end;
    while ((end = in.find("\r\n\r\n")) == in.npos) if (in.size() > MAX_HEAD || !receive()) return closesocket(s), void();
    Request q;
    q.address = address;
    std::istringstream head(in.substr(0, end));
    std::string line;
    head >> q.method >> q.path;
    std::getline(head, line);
    while (std::getline(head, line)) { const auto cut = line.find(':'); if (cut != line.npos) q.headers[lower(line.substr(0, cut))] = trim(line.substr(cut + 1)); }
    const auto length = std::strtoul(q.headers["content-length"].c_str(), nullptr, 10);
    const bool only_head = q.method == "HEAD";
    if (only_head) q.method = "GET";
    Response r;
    if (length > MAX_BODY) r = answer(Json(Json::Object).set("error", Json::str("This is too large.")), 413);
    else {
        while (in.size() < end + 4 + length) if (!receive()) return closesocket(s), void();
        q.body = in.substr(end + 4, length);
        r = handle(q);
    }
    send_all(s, "HTTP/1.1 " + std::to_string(r.status) + (r.status < 300 ? " OK" : r.status == 404 ? " Not Found" : " Error") + "\r\nContent-Type: " + r.type + "\r\nContent-Length: " + std::to_string(r.body.size()) + "\r\nCache-Control: " + r.cache +
        "\r\nConnection: close\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: same-origin\r\nX-Frame-Options: SAMEORIGIN\r\nContent-Security-Policy: default-src 'self'; img-src 'self' data: https:; style-src 'self' 'unsafe-inline' https://fonts.googleapis.com; font-src 'self' https://fonts.gstatic.com\r\n" +
        (r.cookie.empty() ? "" : "Set-Cookie: " + r.cookie + "\r\n") + "\r\n");
    if (!only_head) send_all(s, r.body);
    if (config("log") == "true") std::cout << q.method + " " + q.path + " " + std::to_string(r.status) + "\n" << std::flush;
    closesocket(s);
}
} // namespace

int serve() {
    const std::string host = config("host", "127.0.0.1"), port = config("port", "@@{port}");
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#else
    std::signal(SIGPIPE, SIG_IGN);                          // a visitor who leaves early is not an error
#endif
@@if data
    store = std::make_unique<Store>();
@@end
@@if auth
    secret = load_secret();
@@end
    const Socket s = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_port = htons(static_cast<std::uint16_t>(std::strtoul(port.c_str(), nullptr, 10)));
    inet_pton(AF_INET, host == "localhost" ? "127.0.0.1" : host.c_str(), &at.sin_addr);
#ifndef _WIN32
    const int on = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
#endif
    if (bind(s, reinterpret_cast<sockaddr *>(&at), sizeof at) != 0 || listen(s, 128) != 0) throw Problem("Cannot use port " + port + ". Change it in @@{cfg.file}.");
    const std::string url = "http://" + (host == "0.0.0.0" ? "127.0.0.1" : host) + ":" + port;
    std::cout << APP_NAME << " is running at " << url << "  (stop with Ctrl+C)" << std::endl;
@@if local
    if (config("open_window", "true") == "true") {
#ifdef _WIN32
        const std::string command = "start \"\" " + url;
#elif defined(__APPLE__)
        const std::string command = "open " + url;
#else
        const std::string command = "xdg-open " + url + " >/dev/null 2>&1 &";
#endif
        if (std::system(command.c_str()) != 0) std::cout << "Open the address above in your browser." << std::endl;
    }
@@end
    while (true) {
        sockaddr_in peer{};
        socklen_t size = sizeof peer;
        const Socket c = accept(s, reinterpret_cast<sockaddr *>(&peer), &size);
        if (c == INVALID_SOCKET) continue;
#ifndef _WIN32
        const timeval limit{20, 0};
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
#endif
        char address[64] = "";
        inet_ntop(AF_INET, &peer.sin_addr, address, sizeof address);
        std::thread(serve_one, c, std::string(address)).detach();
    }
}
