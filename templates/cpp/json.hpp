// json.hpp - a small JSON value. Objects keep their order, numbers keep their exact text.
#pragma once
#include "util.hpp"

#include <utility>

struct Json {
    enum Type { Null, False, True, Number, String, Array, Object } type = Null;
    std::string text;                                        // string content or the digits of a number
    std::vector<std::pair<std::string, Json>> items;          // array entries have empty names

    Json() = default;
    Json(Type t, std::string s = "") : type(t), text(std::move(s)) {}
    static Json str(std::string s) { return {String, std::move(s)}; }
    static Json num(long long n) { return {Number, std::to_string(n)}; }
    static Json flag(bool b) { return b ? True : False; }

    const Json *find(const std::string &key) const {
        for (const auto &[k, v] : items) if (k == key) return &v;
        return nullptr;
    }
    /// Plain text of a member: "" for missing and null.
    std::string get(const std::string &key) const {
        const Json *v = find(key);
        return !v || v->type == Null ? "" : v->type == True ? "true" : v->type == False ? "false" : v->text;
    }
    Json &set(const std::string &key, Json v) {
        for (auto &[k, old] : items) if (k == key) { old = std::move(v); return *this; }
        items.emplace_back(key, std::move(v));
        return *this;
    }
    Json &push(Json v) { items.emplace_back("", std::move(v)); return *this; }

    static std::string quote(const std::string &s) {
        std::string out = "\"";
        for (char c : s) {
            const char *from = "\"\\\n\r\t", *hit = c ? std::strchr(from, c) : nullptr;
            if (hit) { out += '\\'; out += "\"\\nrt"[hit - from]; }
            else if (static_cast<unsigned char>(c) < 32) { char u[8]; std::snprintf(u, sizeof u, "\\u%04x", c); out += u; }
            else out += c;
        }
        return out + '"';
    }
    /// indent 0 writes the compact form.
    std::string write(int indent = 0, int depth = 0) const {
        static const char *const words[] = {"null", "false", "true"};
        if (type <= True) return words[type];
        if (type == Number) return text;
        if (type == String) return quote(text);
        const auto line = [&](int d) { return indent ? "\n" + std::string(static_cast<std::size_t>(indent * d), ' ') : std::string(); };
        std::string out(1, type == Object ? '{' : '[');
        for (std::size_t i = 0; i < items.size(); i++) {
            out += (i ? "," : "") + line(depth + 1);
            if (type == Object) out += quote(items[i].first) + (indent ? ": " : ":");
            out += items[i].second.write(indent, depth + 1);
        }
        if (!items.empty()) out += line(depth);
        return out + (type == Object ? '}' : ']');
    }
    /// Codes with leading zeros, like 007, are not numbers in JSON.
    static bool is_number(std::string_view s) {
        std::size_t i = s.substr(0, 1) == "-";
        const auto digits = [&] { const auto from = i; while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) i++; return i > from; };
        const bool zero = i + 1 < s.size() && s[i] == '0' && std::isdigit(static_cast<unsigned char>(s[i + 1]));
        if (zero || !digits()) return false;
        if (i < s.size() && s[i] == '.') { i++; if (!digits()) return false; }
        if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) { i++; if (i < s.size() && (s[i] == '+' || s[i] == '-')) i++; if (!digits()) return false; }
        return i == s.size();
    }
    /// Throws a Problem that names line and column.
    static Json parse(const std::string &s) {
        Reader r{s};
        try {
            Json v = r.value(0);
            if (r.peek()) throw Problem("extra text after the end");
            return v;
        } catch (const Problem &p) {
            const auto before = std::string_view(s).substr(0, r.i);
            const auto nl = before.rfind('\n');
            throw Problem("Line " + std::to_string(std::count(before.begin(), before.end(), '\n') + 1) + ", column " + std::to_string(nl == before.npos ? r.i + 1 : r.i - nl) + ": " + p.what());
        }
    }

private:
    struct Reader {
        const std::string &s;
        std::size_t i = 0;

        char peek() { while (i < s.size() && std::strchr(" \n\r\t", s[i]) && s[i]) i++; return i < s.size() ? s[i] : '\0'; }
        void expect(char c) { if (peek() != c) throw Problem(std::string("expected ") + c); i++; }
        Json value(int depth) {
            const char c = peek();
            if (!c) throw Problem("the text ends too early");
            if (depth > 200) throw Problem("nested too deeply");
            if (c == '{' || c == '[') {
                Json out(c == '{' ? Object : Array);
                const char close = c == '{' ? '}' : ']';
                i++;
                if (peek() == close) { i++; return out; }
                for (;; i++) {
                    std::string key;
                    if (c == '{') {
                        if (peek() != '"') throw Problem("expected a name in double quotes");
                        key = string();
                        expect(':');
                        out.set(key, value(depth + 1));
                    } else out.push(value(depth + 1));
                    if (peek() == close) { i++; return out; }
                    if (peek() != ',') throw Problem(std::string("expected , or ") + close);
                }
            }
            if (c == '"') return Json::str(string());
            for (const auto &[word, type] : {std::pair{"true", True}, {"false", False}, {"null", Null}}) if (!s.compare(i, std::strlen(word), word)) { i += std::strlen(word); return type; }
            const auto n = std::min(s.find_first_not_of("+-0123456789.eE", i), s.size()) - i;
            if (!is_number(std::string_view(s).substr(i, n))) throw Problem("unexpected text");
            i += n;
            return {Number, s.substr(i - n, n)};
        }
        unsigned hex() {
            if (i + 4 > s.size() || s.find_first_not_of("0123456789abcdefABCDEF", i) < i + 4) throw Problem("bad \\u escape");
            i += 4;
            return static_cast<unsigned>(std::stoul(s.substr(i - 4, 4), nullptr, 16));
        }
        std::string string() {
            std::string out;
            for (i++; i < s.size(); i++) {
                const char c = s[i];
                if (c == '"') { i++; return out; }
                if (static_cast<unsigned char>(c) < 32) throw Problem("line breaks are not allowed inside a string");
                if (c != '\\') { out += c; continue; }
                const char e = ++i < s.size() ? s[i] : '\0';
                const char *from = "\"\\/bfnrt", *hit = e ? std::strchr(from, e) : nullptr;
                if (hit) { out += "\"\\/\b\f\n\r\t"[hit - from]; continue; }
                if (e != 'u') throw Problem("unknown escape");
                i++;
                unsigned code = hex();
                if (code >= 0xD800 && code < 0xDC00 && !s.compare(i, 2, "\\u")) { i += 2; code = 0x10000 + ((code - 0xD800) << 10) + hex() - 0xDC00; }
                i--;
                const auto tail = [&](int shift) { out += static_cast<char>(0x80 | (code >> shift & 63)); };
                if (code < 0x80) out += static_cast<char>(code);
                else if (code < 0x800) { out += static_cast<char>(0xC0 | code >> 6); tail(0); }
                else if (code < 0x10000) { out += static_cast<char>(0xE0 | code >> 12); tail(6); tail(0); }
                else { out += static_cast<char>(0xF0 | code >> 18); tail(12); tail(6); tail(0); }
            }
            throw Problem("this string is never closed");
        }
    };
};
