// util.hpp - names of the app and the small helpers every part uses.
#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

inline constexpr const char *APP_NAME = "@@{app.name|json}";
inline constexpr const char *APP_TAGLINE = "@@{app.tagline|json}";
inline constexpr const char *APP_VERSION = "@@{app.version|json}";
inline constexpr const char *APP_AUTHOR = "@@{app.author|json}";

namespace fs = std::filesystem;
using Args = std::map<std::string, std::string>;

/// An error whose text is meant for people.
struct Problem : std::runtime_error {
    explicit Problem(const std::string &text, int status = 400) : std::runtime_error(text), status(status) {}
    int status;                        ///< HTTP status, used by the web server
};

inline std::string lower(std::string s) {
    for (char &c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return s;
}
inline std::string trim(std::string_view s) {
    const char *space = " \t\r\n\v\f";
    const auto a = s.find_first_not_of(space);
    return a == s.npos ? "" : std::string(s.substr(a, s.find_last_not_of(space) - a + 1));
}
inline bool starts_with(std::string_view s, std::string_view prefix) { return s.substr(0, prefix.size()) == prefix; }
inline bool contains(std::string_view s, std::string_view part) { return s.find(part) != s.npos; }
/// Splits at every separator. The last piece is dropped when it is empty, so "a\n" is one line.
inline std::vector<std::string> split(std::string_view s, char separator) {
    std::vector<std::string> out;
    while (!s.empty()) {
        const auto n = s.find(separator);
        out.emplace_back(s.substr(0, n));
        if (n == s.npos) break;
        s.remove_prefix(n + 1);
    }
    return out;
}
inline std::string join(const std::vector<std::string> &parts, std::string_view separator) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); i++) out.append(i ? separator : "").append(parts[i]);
    return out;
}
inline std::string replace_all(std::string s, std::string_view from, std::string_view to, int *count = nullptr) {
    int n = 0;
    for (std::size_t at = 0; !from.empty() && (at = s.find(from, at)) != s.npos; at += to.size(), n++) s.replace(at, from.size(), to);
    if (count) *count = n;
    return s;
}
/// Bytes taken by the first `chars` characters of UTF-8 text.
inline std::size_t utf8_prefix(std::string_view s, std::size_t chars) {
    std::size_t i = 0;
    while (i < s.size() && chars--) for (i++; i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80; i++) {}
    return i;
}
inline std::size_t utf8_length(std::string_view s) {
    return static_cast<std::size_t>(std::count_if(s.begin(), s.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}
inline std::string env(const char *name, const std::string &fallback = "") {
    const char *v = std::getenv(name);
    return v ? v : fallback;
}
/// Throws when the file cannot be read.
inline std::string read_file(const fs::path &path) {
    std::ifstream f(path, std::ios::binary);
    if (!f || fs::is_directory(path)) throw Problem("Cannot read " + path.string());
    return {std::istreambuf_iterator<char>(f), {}};
}
/// Writes to a temporary file first, so a crash never leaves half a file.
inline void write_file(const fs::path &path, const std::string &data) {
    const fs::path tmp = path.string() + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary);
        if (!(f << data) || !f.flush()) throw Problem("Cannot write " + path.string());
    }
    fs::rename(tmp, path);
}
@@if web || kind.cli

/// The project folder is where @@{cfg.file} lives: APP_ROOT, the working folder, or near the program.
inline const fs::path &root() {
    static const fs::path found = [] {
        std::vector<fs::path> places{env("APP_ROOT", ".")};
        std::error_code e;
        const fs::path exe = fs::read_symlink("/proc/self/exe", e);
        if (!e) { places.push_back(exe.parent_path()); places.push_back(exe.parent_path().parent_path()); }
        for (const auto &p : places) if (fs::exists(p / "@@{cfg.file}", e)) return p;
        return places.front();
    }();
    return found;
}
/// A setting from @@{cfg.file}; the environment wins (port -> APP_PORT). The reader understands
/// flat JSON, YAML, TOML, INI and .env files, so the format can change freely.
inline std::string config(const std::string &key, const std::string &fallback = "") {
    static const Args values = [] {
        Args out;
        std::ifstream f(root() / "@@{cfg.file}");
        const auto bare = [](std::string s) {
            s = trim(s);
            while (!s.empty() && std::strchr(",\"' \t", s.back())) s.pop_back();
            s.erase(0, s.find_first_not_of("\"'"));
            return s;
        };
        for (std::string line; std::getline(f, line);) {
            line = trim(line);
            const auto cut = line.find_first_of("=:");
            if (!line.empty() && !std::strchr("{}[#;/", line[0]) && cut != line.npos) out[lower(bare(line.substr(0, cut)))] = bare(line.substr(cut + 1));
        }
        return out;
    }();
    std::string name = "APP_";
    for (char c : key) name += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    const auto found = values.find(key);
    return env(name.c_str(), found == values.end() ? fallback : found->second);
}
@@end
@@if auth || need.sha

/// SHA-256 (FIPS 180-4).
class Sha256 {
public:
    Sha256 &add(std::string_view data) {
        total += data.size();
        for (char c : data) { block[fill++] = static_cast<std::uint8_t>(c); if (fill == 64) { compress(); fill = 0; } }
        return *this;
    }
    std::string raw() {                /// 32 bytes; the object is used up afterwards
        const std::uint64_t bits = total * 8;
        add(std::string_view("\x80", 1));
        while (fill != 56) add(std::string_view("\0", 1));
        std::string size;
        for (int i = 56; i >= 0; i -= 8) size += static_cast<char>(bits >> i);
        add(size);
        std::string out;
        for (std::uint32_t v : h) for (int i = 24; i >= 0; i -= 8) out += static_cast<char>(v >> i);
        return out;
    }

private:
    std::array<std::uint32_t, 8> h{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::array<std::uint8_t, 64> block{};
    std::size_t fill = 0;
    std::uint64_t total = 0;

    void compress() {
        static constexpr std::uint32_t K[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
            0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
            0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
            0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        const auto rot = [](std::uint32_t x, int n) { return x >> n | x << (32 - n); };
        std::uint32_t w[64];
        for (std::size_t i = 0; i < 16; i++) w[i] = std::uint32_t(block[i * 4]) << 24 | std::uint32_t(block[i * 4 + 1]) << 16 | std::uint32_t(block[i * 4 + 2]) << 8 | block[i * 4 + 3];
        for (int i = 16; i < 64; i++) w[i] = w[i - 16] + (rot(w[i - 15], 7) ^ rot(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (rot(w[i - 2], 17) ^ rot(w[i - 2], 19) ^ w[i - 2] >> 10);
        auto v = h;
        for (int i = 0; i < 64; i++) {
            const std::uint32_t t1 = v[7] + (rot(v[4], 6) ^ rot(v[4], 11) ^ rot(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
            const std::uint32_t t2 = (rot(v[0], 2) ^ rot(v[0], 13) ^ rot(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            v = {t1 + t2, v[0], v[1], v[2], v[3] + t1, v[4], v[5], v[6]};
        }
        for (std::size_t i = 0; i < 8; i++) h[i] += v[i];
    }
};
inline std::string to_hex(std::string_view data) {
    std::string out;
    for (char c : data) { out += "0123456789abcdef"[static_cast<unsigned char>(c) >> 4]; out += "0123456789abcdef"[c & 15]; }
    return out;
}
@@end
