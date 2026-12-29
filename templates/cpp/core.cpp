// core.cpp - see core.hpp for the idea.
#include "core.hpp"
@@if need.json
#include "json.hpp"
@@end

@@if use.csv_stats
#include <cmath>
@@end
#include <cstdio>
@@if use.markdown_to_html
#include <regex>
@@end
@@if use.port_scan || use.system_info
#include <thread>
@@end
@@if use.dns_lookup || use.sort_lines
#include <set>
@@end
@@if need.csv
#include <utility>
@@end
@@if use.http_request || use.port_scan || use.dns_lookup || use.system_info
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#define popen _popen
#define pclose _pclose
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/utsname.h>
#include <unistd.h>
#endif
@@end

namespace {

@@if use.find_files || use.search_text || use.port_scan
constexpr std::size_t LIMIT = 2000;                      // most lines any search returns

@@end
@@if need.walk || need.notes || use.hash_file
fs::path home_path(const std::string &path) {
    if (path == "~" || starts_with(path, "~/")) return env("HOME", env("USERPROFILE", ".")) + path.substr(1);
    return path.empty() ? "." : path;
}

@@end
@@if need.walk
/// Every regular file below a folder, skipping hidden folders and links.
void walk(const fs::path &dir, std::vector<fs::path> &out) {
    std::error_code e;
    std::vector<fs::directory_entry> all;
    for (fs::directory_iterator it(dir, e), end; !e && it != end; it.increment(e)) all.push_back(*it);
    std::sort(all.begin(), all.end());
    for (const auto &x : all) if (!x.is_symlink(e) && x.is_regular_file(e)) out.push_back(x.path());
    for (const auto &x : all) if (!x.is_symlink(e) && x.is_directory(e) && x.path().filename().string()[0] != '.') walk(x.path(), out);
}
std::vector<fs::path> files_in(const std::string &folder) {
    const fs::path root = home_path(folder);
    if (!fs::is_directory(root)) throw Problem("Folder not found: " + root.string());
    std::vector<fs::path> out;
    walk(root, out);
    return out;
}

@@end
@@if use.find_files || use.disk_usage
std::string size_text(std::uintmax_t n) {
    if (n < 1024) return std::to_string(n) + " B";
    double f = static_cast<double>(n);
    int i = -1;
    while (f >= 1024 && i < 3) { f /= 1024; i++; }
    char out[32];
    std::snprintf(out, sizeof out, "%.1f %s", f, std::array{"KB", "MB", "GB", "TB"}[static_cast<std::size_t>(i)]);
    return out;
}
std::uintmax_t size_of(const fs::path &p) { std::error_code e; const auto n = fs::file_size(p, e); return e ? 0 : n; }

@@end
@@if use.search_text || use.replace_in_files
/// Empty for binary files and anything unreadable.
std::string read_text(const fs::path &path) {
    try {
        std::string text = read_file(path);
        return contains(std::string_view(text).substr(0, 4096), std::string_view("\0", 1)) ? "" : text;
    } catch (const Problem &) { return ""; }
}

@@end
@@if need.csv
using Row = std::vector<std::string>;

/// All rows; the first one is the header. The separator (comma, semicolon or tab) is detected.
std::vector<Row> table(const std::string &text) {
    const std::string first = text.substr(0, text.find('\n'));
    char sep = ',';
    for (char c : {';', '\t'}) if (std::count(first.begin(), first.end(), c) > std::count(first.begin(), first.end(), sep)) sep = c;
    std::vector<Row> rows;
    Row row;
    std::string cell;
    bool quoted = false;
    const auto end_row = [&] {
        row.push_back(std::exchange(cell, {}));
        if (row.size() > 1 || !row[0].empty()) { if (!rows.empty() && row.size() < rows[0].size()) row.resize(rows[0].size()); rows.push_back(row); }
        row.clear();
    };
    for (std::size_t i = 0; i < text.size(); i++) {
        const char c = text[i];
        if (quoted) {
            if (c != '"') cell += c;
            else if (i + 1 < text.size() && text[i + 1] == '"') { cell += '"'; i++; }
            else quoted = false;
        } else if (c == '"' && cell.empty()) quoted = true;
        else if (c == sep) row.push_back(std::exchange(cell, {}));
        else if (c == '\n') end_row();
        else if (c != '\r') cell += c;
    }
    end_row();
    if (rows.empty()) throw Problem("Paste a table with a header row first.");
    return rows;
}

@@end
@@if use.csv_stats || use.csv_sort
bool number(const std::string &s, double &out) {
    char *end = nullptr;
    if (s.empty() || std::isspace(static_cast<unsigned char>(s[0])) || s.find_first_of("xXnN") != s.npos) return false;
    out = std::strtod(s.c_str(), &end);
    return !*end;
}

@@end
@@if use.json_to_csv || use.csv_filter || use.csv_sort
std::string write_csv(const std::vector<Row> &rows) {
    std::string out;
    for (const Row &r : rows) {
        for (std::size_t i = 0; i < r.size(); i++) out += (i ? "," : "") + (r[i].find_first_of("\",\r\n") == r[i].npos ? r[i] : '"' + replace_all(r[i], "\"", "\"\"") + '"');
        out += '\n';
    }
    return out;
}

@@end
@@if use.csv_filter || use.csv_sort
std::size_t column(const Row &head, const std::string &name) {
    for (std::size_t i = 0; i < head.size(); i++) if (lower(trim(head[i])) == lower(trim(name))) return i;
    throw Problem("No column named '" + name + "'. Columns: " + join(head, ", "));
}

@@end
@@if use.http_request
/// Uses the curl program, which ships with Linux, macOS and Windows 10 or newer. Everything
/// goes through a private config file, so no value is ever interpreted by a shell.
struct TempFile {
    std::string path;
    explicit TempFile(const std::string &data) {
#ifdef _WIN32
        char dir[MAX_PATH], name[MAX_PATH];
        if (!GetTempPathA(sizeof dir, dir) || !GetTempFileNameA(dir, "app", 0, name)) throw Problem("Cannot create a temporary file.");
        path = name;
#else
        path = env("TMPDIR", "/tmp") + "/app-XXXXXX";
        const int fd = mkstemp(path.data());
        if (fd < 0) throw Problem("Cannot create a temporary file.");
        close(fd);
#endif
        std::ofstream(path, std::ios::binary) << data;
    }
    ~TempFile() { std::remove(path.c_str()); }
    TempFile(const TempFile &) = delete;
    TempFile &operator=(const TempFile &) = delete;
};
std::string http_request(Args &a) {
    const std::string url = contains(a["url"], "://") ? a["url"] : "https://" + a["url"], &body = a["body"];
    if (!starts_with(url, "http://") && !starts_with(url, "https://")) throw Problem("Only http and https addresses are supported.");
    std::string c = "silent\nshow-error\ninclude\nmax-time = 30\nheader = \"Expect:\"\n";
    const auto option = [&c](const std::string &name, const std::string &value) { c += name + " = \"" + replace_all(replace_all(replace_all(value, "\\", "\\\\"), "\"", "\\\""), "\n", "\\n") + "\"\n"; };
    option("user-agent", "@@{app.slug}/@@{app.version|json}");
    option("url", url);
    if (lower(a["method"]) == "head") c += "head\n"; else option("request", a["method"].empty() ? "GET" : a["method"]);
    for (const auto &line : split(a["headers"], '\n')) if (contains(line, ":")) option("header", trim(line));
    const TempFile data(body);
    if (!body.empty()) {
        if (!contains(lower(a["headers"]), "content-type:")) option("header", body[0] == '{' || body[0] == '[' ? "Content-Type: application/json" : "Content-Type: text/plain");
        option("data-binary", "@" + data.path);
    }
    const TempFile options(c);
    std::FILE *p = popen(("curl --config \"" + options.path + "\" 2>&1").c_str(), "r");
    if (!p) throw Problem("Please install curl first.");
    std::string text;
    char part[8192];
    for (std::size_t n; (n = std::fread(part, 1, sizeof part, p)) > 0;) text.append(part, n);
    if (pclose(p) != 0) throw Problem("Request failed: " + (trim(text).empty() ? "please install curl first" : trim(text)));
    const auto end = text.find("\r\n\r\n"), space = text.find(' ');      // status line and headers, then the body
    if (end == text.npos || space == text.npos) return text;
    return "HTTP" + replace_all(text.substr(space, end - space), "\r", "") + "\n\n" + text.substr(end + 4);
}

@@end
@@if use.port_scan || use.dns_lookup
/// Addresses of a host as (family, raw bytes, text).
struct Address { int family; sockaddr_storage raw; socklen_t size; std::string text; };
std::vector<Address> resolve(const std::string &host, int family) {
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    addrinfo hints{}, *found = nullptr;
    hints.ai_family = family;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(trim(host).c_str(), nullptr, &hints, &found) != 0) throw Problem("No address found for " + host);
    std::vector<Address> out;
    for (addrinfo *f = found; f; f = f->ai_next) {
        Address x{f->ai_family, {}, static_cast<socklen_t>(f->ai_addrlen), {}};
        std::memcpy(&x.raw, f->ai_addr, f->ai_addrlen);
        char ip[64] = "";
        const void *bytes = f->ai_family == AF_INET ? static_cast<const void *>(&reinterpret_cast<sockaddr_in *>(&x.raw)->sin_addr) : &reinterpret_cast<sockaddr_in6 *>(&x.raw)->sin6_addr;
        inet_ntop(f->ai_family, bytes, ip, sizeof ip);
        x.text = ip;
        out.push_back(x);
    }
    freeaddrinfo(found);
    return out;
}

@@end
@@if use.port_scan
#ifdef _WIN32
using Poll = WSAPOLLFD;
inline void close_socket(SOCKET s) { closesocket(s); }
inline void no_wait(SOCKET s) { u_long on = 1; ioctlsocket(s, FIONBIO, &on); }
inline void wait_for(Poll *p, std::size_t n) { WSAPoll(p, static_cast<ULONG>(n), 100); }
#else
using Poll = pollfd;
inline void close_socket(int s) { close(s); }
inline void no_wait(int s) { fcntl(s, F_SETFL, O_NONBLOCK); }
inline void wait_for(Poll *p, std::size_t n) { poll(p, static_cast<nfds_t>(n), 100); }
#endif
std::string port_scan(Args &a) {
    std::vector<int> wanted, open;
    for (const auto &part : split(replace_all(a["ports"], " ", ""), ',')) {
        if (part.empty()) continue;
        const auto dash = part.find('-');
        const std::string low = part.substr(0, dash), high = dash == part.npos ? low : part.substr(dash + 1);
        if (low.empty() || high.empty() || (low + high).find_first_not_of("0123456789") != low.npos || low.size() > 6 || high.size() > 6) throw Problem("Not a port: " + part);
        for (int p = std::stoi(low); p <= std::stoi(high) && wanted.size() < LIMIT; p++) if (p > 0 && p < 65536) wanted.push_back(p);
    }
    Address to = resolve(a["host"], AF_INET).front();
    for (std::size_t from = 0; from < wanted.size(); from += 64) {       // 64 connections at a time
        const std::size_t n = std::min<std::size_t>(64, wanted.size() - from);
        std::vector<Poll> p(n);
        for (std::size_t i = 0; i < n; i++) {
            reinterpret_cast<sockaddr_in *>(&to.raw)->sin_port = htons(static_cast<std::uint16_t>(wanted[from + i]));
            p[i].fd = socket(AF_INET, SOCK_STREAM, 0);
            p[i].events = POLLOUT;
            no_wait(p[i].fd);
            connect(p[i].fd, reinterpret_cast<sockaddr *>(&to.raw), to.size);
        }
        for (int t = 0; t < 6 && std::any_of(p.begin(), p.end(), [](const Poll &x) { return !x.revents; }); t++) wait_for(p.data(), n);
        for (std::size_t i = 0; i < n; i++) {
            int problem = 1;
            socklen_t size = sizeof problem;
            getsockopt(p[i].fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&problem), &size);
            if ((p[i].revents & POLLOUT) && !(p[i].revents & (POLLERR | POLLHUP)) && !problem) open.push_back(wanted[from + i]);
            close_socket(p[i].fd);
        }
    }
    std::string out;
    for (int p : open) out += std::to_string(p) + "\topen\n";
    return out + std::to_string(open.size()) + " of " + std::to_string(wanted.size()) + " ports open on " + a["host"] + " (" + to.text + ")";
}

@@end
@@if use.dns_lookup
std::string dns_lookup(Args &a) {
    std::set<std::string> found;
    for (const auto &x : resolve(a["host"], AF_UNSPEC)) found.insert(x.text);
    return join({found.begin(), found.end()}, "\n");
}

@@end
@@if use.find_files
std::string find_files(Args &a) {
    std::vector<std::string> hits;
    for (const auto &p : files_in(a["dir"])) if (hits.size() < LIMIT && contains(lower(p.filename().string()), lower(a["pattern"]))) hits.push_back(p.string() + "\t" + size_text(size_of(p)));
    hits.push_back(std::to_string(hits.size()) + " files");
    return join(hits, "\n");
}

@@end
@@if use.search_text
std::string search_text(Args &a) {
    if (a["query"].empty()) throw Problem("Enter the text to search for.");
    std::vector<std::string> hits;
    for (const auto &p : files_in(a["dir"])) {
        int number = 0;
        for (const auto &line : split(read_text(p), '\n')) {
            number++;
            if (hits.size() >= LIMIT || !contains(line, a["query"])) continue;
            const std::string t = trim(line);
            hits.push_back(p.string() + ":" + std::to_string(number) + ": " + t.substr(0, utf8_prefix(t, 200)));
        }
    }
    hits.push_back(std::to_string(hits.size()) + " matches");
    return join(hits, "\n");
}

@@end
@@if use.bulk_rename
std::string bulk_rename(Args &a) {
    const bool apply = a["apply"] == "yes";
    if (a["find"].empty() || contains(a["replace"], "/")) throw Problem("Enter the text to find. The new text cannot contain a slash.");
    std::vector<std::string> lines;
    int count = 0;
    for (const auto &p : files_in(a["dir"])) {
        const std::string name = p.filename().string();
        if (!contains(name, a["find"])) continue;
        const fs::path target = p.parent_path() / replace_all(name, a["find"], a["replace"]);
        if (fs::exists(target)) { lines.push_back("skipped, already exists: " + target.string()); continue; }
        lines.push_back(p.string() + " -> " + target.filename().string());
        count++;
        if (apply) fs::rename(p, target);
    }
    lines.push_back(std::to_string(count) + " files " + (apply ? "renamed" : "would be renamed. Turn on 'Apply changes' to do it."));
    return join(lines, "\n");
}

@@end
@@if use.replace_in_files
std::string replace_in_files(Args &a) {
    const bool apply = a["apply"] == "yes";
    if (a["find"].empty()) throw Problem("Enter the text to find.");
    std::vector<std::string> lines;
    int total = 0;
    for (const auto &p : files_in(a["dir"])) {
        int count = 0;
        const std::string changed = replace_all(read_text(p), a["find"], a["replace"], &count);
        if (!count) continue;
        lines.push_back(p.string() + ": " + std::to_string(count));
        total += count;
        if (apply) write_file(p, changed);
    }
    lines.push_back(std::to_string(total) + " matches " + (apply ? "replaced" : "would be replaced. Turn on 'Apply changes' to do it."));
    return join(lines, "\n");
}

@@end
@@if use.hash_file
std::string hash_file(Args &a) {
    std::ifstream f(home_path(a["path"]), std::ios::binary);
    if (!f || fs::is_directory(home_path(a["path"]))) throw Problem("This file cannot be opened: " + a["path"]);
    Sha256 hash;
    std::vector<char> part(65536);
    while (f.read(part.data(), static_cast<std::streamsize>(part.size())), f.gcount() > 0) hash.add({part.data(), static_cast<std::size_t>(f.gcount())});
    return to_hex(hash.raw()) + "  " + a["path"];
}

@@end
@@if use.disk_usage
std::string disk_usage(Args &a) {
    const fs::path root = home_path(a["dir"]);
    std::vector<std::pair<std::string, std::uintmax_t>> sizes;
    std::uintmax_t total = 0;
    for (const auto &p : files_in(a["dir"])) {
        const fs::path rel = p.lexically_relative(root);
        const std::string name = rel.begin()->string() + (rel.has_parent_path() ? "/" : "");
        auto at = std::find_if(sizes.begin(), sizes.end(), [&](const auto &s) { return s.first == name; });
        if (at == sizes.end()) at = sizes.insert(at, {name, 0});
        at->second += size_of(p);
        total += size_of(p);
    }
    std::stable_sort(sizes.begin(), sizes.end(), [](const auto &x, const auto &y) { return x.second > y.second; });
    sizes.emplace_back("total", total);
    std::string out;
    for (const auto &[name, n] : sizes) { const std::string s = size_text(n); out += (out.empty() ? "" : "\n") + std::string(s.size() < 10 ? 10 - s.size() : 0, ' ') + s + "  " + name; }
    return out;
}

@@end
@@if use.json_format
std::string json_format(Args &a) { return Json::parse(a["text"]).write(2); }

@@end
@@if use.markdown_to_html
std::string escape(const std::string &s) {
    return replace_all(replace_all(replace_all(replace_all(replace_all(s, "&", "&amp;"), "<", "&lt;"), ">", "&gt;"), "\"", "&quot;"), "'", "&#x27;");
}
std::string inline_text(const std::string &s) {
    static const std::vector<std::pair<std::regex, std::string>> rules = {
        {std::regex("`([^`]+)`"), "<code>$1</code>"}, {std::regex(R"(\*\*([^*]+)\*\*)"), "<strong>$1</strong>"}, {std::regex(R"(\*([^*]+)\*)"), "<em>$1</em>"},
        {std::regex(R"(\[([^\]]+)\]\(((?:https?:|/|#|mailto:)[^)\s]*)\))"), "<a href=\"$2\">$1</a>"}};
    std::string out = escape(s);
    for (const auto &[find, replace] : rules) out = std::regex_replace(out, find, replace);
    return out;
}
std::string markdown_to_html(Args &a) {
    std::vector<std::string> out, para, lines = split(a["text"], '\n');
    bool in_list = false, in_code = false;
    lines.emplace_back();                                                // an empty line at the end closes everything
    for (std::size_t i = 0; i < lines.size(); i++) {
        const std::string &line = lines[i], t = trim(line);
        const bool fence = starts_with(line, "```"), item = !in_code && (starts_with(t, "- ") || starts_with(t, "* "));
        const std::size_t level = std::min(line.find_first_not_of('#'), line.size());
        const bool heading = level >= 1 && level <= 6 && level < line.size() && line[level] == ' ';
        if (in_code && !fence) { if (i + 1 < lines.size()) out.push_back(escape(line)); continue; }
        if (!fence && !item && !heading && !t.empty()) { para.push_back(t); continue; }
        if (!para.empty()) { out.push_back("<p>" + inline_text(join(para, " ")) + "</p>"); para.clear(); }
        if (in_list && !item) { out.push_back("</ul>"); in_list = false; }
        if (fence) { out.push_back(in_code ? "</code></pre>" : "<pre><code>"); in_code = !in_code; }
        else if (item) { if (!in_list) out.push_back("<ul>"); in_list = true; out.push_back("<li>" + inline_text(trim(t.substr(2))) + "</li>"); }
        else if (heading) { const std::string h = "h" + std::to_string(level) + ">"; out.push_back("<" + h + inline_text(trim(line.substr(level))) + "</" + h); }
    }
    return join(out, "\n");
}

@@end
@@if use.text_stats
std::string text_stats(Args &a) {
    const std::string &t = a["text"];
    std::istringstream in(t);
    const auto words = std::distance(std::istream_iterator<std::string>(in), {});
    return "Lines\t" + std::to_string(split(t, '\n').size()) + "\nWords\t" + std::to_string(words) + "\nCharacters\t" + std::to_string(utf8_length(t)) + "\nBytes\t" + std::to_string(t.size()) + "\nReading time\t" + std::to_string(std::max<long>(1, (words + 110) / 220)) + " min";
}

@@end
@@if use.sort_lines
std::string sort_lines(Args &a) {
    auto lines = split(a["text"], '\n');
    std::sort(lines.begin(), lines.end());
    if (a["unique"] == "yes") lines.erase(std::unique(lines.begin(), lines.end()), lines.end());
    return join(lines, "\n");
}

@@end
@@if use.json_to_yaml
std::string yaml_scalar(const Json &v) {
    static const std::vector<std::string> words = {"true", "false", "null", "yes", "no", "on", "off"};
    const std::string &s = v.text;
    const auto ok = [](char c) { return (c > 0 && std::isalnum(static_cast<unsigned char>(c))) || (c && std::strchr("_ ./@-", c)); };
    const bool plain = v.type == Json::String && !s.empty() && ((s[0] > 0 && std::isalpha(static_cast<unsigned char>(s[0]))) || s[0] == '_') && s.back() != ' ' && std::all_of(s.begin(), s.end(), ok) && std::find(words.begin(), words.end(), lower(s)) == words.end();
    return plain ? s : v.write();
}
std::vector<std::string> yaml_lines(const Json &v, const std::string &pad) {
    std::vector<std::string> out;
    for (const auto &[key, x] : v.items) {
        const std::string lead = pad + (v.type == Json::Object ? yaml_scalar(Json::str(key)) + ":" : "-");
        if (x.items.empty()) { out.push_back(lead + " " + yaml_scalar(x)); continue; }
        auto inner = yaml_lines(x, pad + "  ");
        if (v.type == Json::Array) inner[0] = pad + "- " + trim(inner[0]);     // first member next to the dash
        else out.push_back(lead);
        out.insert(out.end(), inner.begin(), inner.end());
    }
    return out;
}
std::string json_to_yaml(Args &a) {
    const Json v = Json::parse(a["text"]);
    return v.items.empty() ? yaml_scalar(v) : join(yaml_lines(v, ""), "\n");
}

@@end
@@if use.csv_to_json
std::string csv_to_json(Args &a) {
    const auto rows = table(a["text"]);
    Json out(Json::Array);
    for (std::size_t r = 1; r < rows.size(); r++) {
        Json o(Json::Object);
        for (std::size_t c = 0; c < rows[0].size(); c++) o.set(rows[0][c], {Json::is_number(rows[r][c]) ? Json::Number : Json::String, rows[r][c]});
        out.push(o);
    }
    return out.write(2);
}

@@end
@@if use.json_to_csv
std::string json_to_csv(Args &a) {
    const Json list = Json::parse(a["text"]);
    if (list.type != Json::Array || !std::all_of(list.items.begin(), list.items.end(), [](const auto &x) { return x.second.type == Json::Object; })) throw Problem("Expected an array of objects, like [{\"name\": \"Ada\"}].");
    std::vector<Row> rows(1);
    for (const auto &item : list.items) for (const auto &member : item.second.items) if (std::find(rows[0].begin(), rows[0].end(), member.first) == rows[0].end()) rows[0].push_back(member.first);
    for (const auto &item : list.items) {
        Row r;
        for (const auto &key : rows[0]) { const Json *v = item.second.find(key); r.push_back(v && (v->type == Json::Array || v->type == Json::Object) ? v->write() : item.second.get(key)); }
        rows.push_back(r);
    }
    return write_csv(rows);
}

@@end
@@if need.b64
constexpr std::string_view BASE64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

@@end
@@if use.base64_encode
std::string base64_encode(Args &a) {
    const std::string &s = a["text"];
    std::string out;
    for (std::size_t i = 0; i < s.size(); i += 3) {
        const auto at = [&](std::size_t k) { return k < s.size() ? static_cast<unsigned char>(s[k]) : 0u; };
        const unsigned v = at(i) << 16 | at(i + 1) << 8 | at(i + 2);
        out += BASE64[v >> 18];
        out += BASE64[v >> 12 & 63];
        out += i + 1 < s.size() ? BASE64[v >> 6 & 63] : '=';
        out += i + 2 < s.size() ? BASE64[v & 63] : '=';
    }
    return out;
}

@@end
@@if use.base64_decode
std::string base64_decode(Args &a) {
    std::string s, out;
    for (char c : a["text"]) if (!std::isspace(static_cast<unsigned char>(c))) s += c;
    const auto body = std::min(s.find('='), s.size()), pads = s.size() - body;
    if (s.size() % 4 || pads > 2 || s.substr(body) != std::string(pads, '=') || s.substr(0, body).find_first_not_of(BASE64) != s.npos) throw Problem("This is not valid Base64.");
    for (std::size_t i = 0; i < s.size(); i += 4) {
        unsigned v = 0;
        for (std::size_t k = i; k < i + 4; k++) v = v << 6 | (s[k] == '=' ? 0u : static_cast<unsigned>(BASE64.find(s[k])));
        for (int shift : {16, 8, 0}) out += static_cast<char>(v >> shift);
    }
    out.resize(out.size() - pads);
    return out;
}

@@end
@@if use.url_encode
std::string url_encode(Args &a) {
    std::string out;
    for (char c : a["text"]) {
        char hex[4];
        std::snprintf(hex, sizeof hex, "%%%02X", static_cast<unsigned char>(c));
        out += (c > 0 && std::isalnum(static_cast<unsigned char>(c))) || (c && std::strchr("-_.~", c)) ? std::string(1, c) : hex;
    }
    return out;
}

@@end
@@if use.hash_text
std::string hash_text(Args &a) { return to_hex(Sha256().add(a["text"]).raw()); }

@@end
@@if use.timestamp
std::string timestamp(Args &a) {
    const std::string v = trim(a["value"]);
    char out[160], *end = nullptr;
    const long long t = std::strtoll(v.c_str(), &end, 10);
    // Both directions use the day-count formulas from howardhinnant.github.io/date_algorithms.html
    if (!v.empty() && !*end) {
        const long long days = (t >= 0 ? t : t - 86399) / 86400, secs = t - days * 86400, z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
        const long long doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
        const long long d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9, y = yoe + era * 400 + (m <= 2);
        std::snprintf(out, sizeof out, "%04lld-%02lld-%02lld %02lld:%02lld:%02lld UTC", y, m, d, secs / 3600, secs / 60 % 60, secs % 60);
        return out;
    }
    int y, m, d, h = 0, mi = 0, s = 0;
    if (std::sscanf(v.c_str(), "%4d-%2d-%2d%*1[ T]%2d:%2d:%2d", &y, &m, &d, &h, &mi, &s) < 3 || m < 1 || m > 12 || d < 1 || d > 31) throw Problem("Use Unix seconds or YYYY-MM-DD HH:MM:SS.");
    const long long yy = y - (m <= 2), era = (yy >= 0 ? yy : yy - 399) / 400, yoe = yy - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return std::to_string((era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468) * 86400 + h * 3600 + mi * 60 + s);
}

@@end
@@if use.csv_stats
std::string csv_stats(Args &a) {
    const auto rows = table(a["text"]);
    std::string out = "column\tfilled\tempty\tmin\tmax\tmean\n";
    for (std::size_t c = 0; c < rows[0].size(); c++) {
        std::vector<std::string> cells;
        double low = HUGE_VAL, high = -HUGE_VAL, sum = 0, x = 0;
        std::size_t numbers = 0;
        for (std::size_t r = 1; r < rows.size(); r++) {
            if (rows[r][c].empty()) continue;
            cells.push_back(rows[r][c]);
            if (number(rows[r][c], x)) { numbers++; sum += x; low = std::min(low, x); high = std::max(high, x); }
        }
        std::string tail = (cells.empty() ? "" : *std::min_element(cells.begin(), cells.end())) + "\t" + (cells.empty() ? "" : *std::max_element(cells.begin(), cells.end())) + "\t-";
        if (!cells.empty() && numbers == cells.size()) { char text[128]; std::snprintf(text, sizeof text, "%.15g\t%.15g\t%.4g", low, high, sum / static_cast<double>(numbers)); tail = text; }
        out += rows[0][c] + "\t" + std::to_string(cells.size()) + "\t" + std::to_string(rows.size() - 1 - cells.size()) + "\t" + tail + "\n";
    }
    return out + std::to_string(rows.size() - 1) + " rows";
}

@@end
@@if use.csv_filter
std::string csv_filter(Args &a) {
    auto rows = table(a["text"]);
    const std::size_t c = column(rows[0], a["column"]);
    rows.erase(std::remove_if(rows.begin() + 1, rows.end(), [&](const Row &r) { return !contains(lower(r[c]), lower(a["contains"])); }), rows.end());
    return write_csv(rows);
}

@@end
@@if use.csv_sort
std::string csv_sort(Args &a) {
    auto rows = table(a["text"]);
    const std::size_t c = column(rows[0], a["column"]);
    const bool down = a["order"] == "desc";
    std::stable_sort(rows.begin() + 1, rows.end(), [&](const Row &p, const Row &q) {      // numbers first, in numeric order, then text
        const std::string &x = down ? q[c] : p[c], &y = down ? p[c] : q[c];
        double m = 0, n = 0;
        const bool xn = number(x, m), yn = number(y, n);
        return xn && yn ? m < n : xn != yn ? xn : lower(x) < lower(y);
    });
    return write_csv(rows);
}

@@end
@@if use.system_info
std::string system_info(Args &) {
    std::string system = "Windows", machine = sizeof(void *) == 8 ? "64-bit" : "32-bit", host = env("COMPUTERNAME");
#ifndef _WIN32
    utsname u{};
    if (uname(&u) == 0) { system = std::string(u.sysname) + " " + u.release; machine = u.machine; host = u.nodename; }
#endif
    return "System\t" + system + "\nMachine\t" + machine + "\nProcessors\t" + std::to_string(std::thread::hardware_concurrency()) + "\nHost\t" + host + "\nRuntime\tnative, built with C++\nFolder\t" + fs::current_path().string();
}

@@end
@@if need.notes
fs::path notes_file() { return home_path("~/.@@{app.slug}-notes.txt"); }
std::vector<std::string> notes() {
    std::vector<std::string> out;
    std::ifstream f(notes_file());
    for (std::string line; std::getline(f, line);) if (!line.empty()) out.push_back(line);
    return out;
}

@@end
@@if use.note_add || use.note_remove
void save_notes(const std::vector<std::string> &all) { write_file(notes_file(), join(all, "\n") + (all.empty() ? "" : "\n")); }

@@end
@@if use.note_add
std::string note_add(Args &a) {
    auto all = notes();
    std::istringstream in(a["text"]);
    const std::vector<std::string> words{std::istream_iterator<std::string>(in), {}};
    if (words.empty()) throw Problem("The note is empty.");
    all.push_back(join(words, " "));
    save_notes(all);
    return "Saved as note " + std::to_string(all.size()) + ".";
}

@@end
@@if use.note_list
std::string note_list(Args &) {
    auto all = notes();
    for (std::size_t i = 0; i < all.size(); i++) all[i] = std::to_string(i + 1) + "\t" + all[i];
    return all.empty() ? "No notes yet." : join(all, "\n");
}

@@end
@@if use.note_remove
std::string note_remove(Args &a) {
    auto all = notes();
    const long i = std::strtol(a["number"].c_str(), nullptr, 10);
    if (i < 1 || static_cast<std::size_t>(i) > all.size()) throw Problem("There is no note " + a["number"] + ".");
    const std::string gone = all[static_cast<std::size_t>(i) - 1];
    all.erase(all.begin() + (i - 1));
    save_notes(all);
    return "Removed: " + gone;
}

@@end
@@for c in cmds
@@if c.custom
/// @@{c.help|comment}
std::string @@{c.id}(@@{?c.params:Args &a}@@{?!c.params:Args &}) {
    // Your code goes here. As a start it fills the text below with the values entered.
    std::string out = "@@{c.template|json}";
@@for p in c.params
    out = replace_all(out, "{@@{p.name}}", a["@@{p.name}"]);
@@end
    return out;
}

@@end
@@end
} // namespace

const std::vector<Command> &commands() {
    static const std::vector<Command> table = {
@@for c in cmds
        {"@@{c.id}", "@@{c.name}", "@@{c.title|json}", "@@{c.help|json}", @@{c.id}, {
@@for p in c.params
            {"@@{p.name}", "@@{p.label|json}", "@@{p.type}", "@@{p.default|json}", {@@{p.choice_quoted}}},
@@end
        }},
@@end
    };
    return table;
}
const Command *find_command(const std::string &id) {
    for (const auto &c : commands()) if (c.id == id || c.name == id) return &c;
    return nullptr;
}
std::string run(const std::string &id, const Args &args) {
    const Command *c = find_command(id);
    if (!c) throw Problem("Unknown command: " + id);
    Args values;
    for (const auto &p : c->params) values[p.name] = args.count(p.name) ? args.at(p.name) : p.fallback;
    return c->run(values);
}
