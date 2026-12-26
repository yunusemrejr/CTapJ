// tui.cpp - full-screen terminal interface. Uses only ANSI escape codes.
#include "core.hpp"

#include <iostream>
#include <optional>
#ifdef _WIN32
#include <conio.h>
#include <io.h>
#include <windows.h>
#define isatty _isatty
#else
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace {
const std::string BAR = "\033[48;2;@@{brand.primary_rgb}m\033[38;2;@@{brand.on_primary_rgb}m", PICK = "\033[1;38;2;@@{brand.accent_rgb}m";
const std::string DIM = "\033[2m", BOLD = "\033[1m", OFF = "\033[0m";
constexpr int MENU = 28;

/// Raw keyboard input for as long as the object lives; restores the terminal afterwards.
class Terminal {
public:
    bool ready = false;
    int cols = 80, rows = 24;
#ifdef _WIN32
    Terminal() { HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE); SetConsoleOutputCP(CP_UTF8); ready = isatty(0) && GetConsoleMode(h, &saved) && SetConsoleMode(h, saved | 4); enter(); }
    ~Terminal() { leave(); if (ready) SetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), saved); }
    std::string key() {
        const int c = _getch();
        if (c == 0 || c == 224) switch (_getch()) { case 72: return "up"; case 80: return "down"; case 73: return "pgup"; case 81: return "pgdn"; default: return ""; }
        switch (c) { case 13: return "enter"; case 27: return "esc"; case 9: return "tab"; case 8: return "back"; case 3: return "quit"; default: return std::string(1, static_cast<char>(c)); }
    }
    void measure() { CONSOLE_SCREEN_BUFFER_INFO i; if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &i)) { cols = i.srWindow.Right - i.srWindow.Left + 1; rows = i.srWindow.Bottom - i.srWindow.Top + 1; } }
private:
    DWORD saved = 0;
#else
    Terminal() {
        if (!isatty(0) || !isatty(1) || tcgetattr(0, &saved) != 0) return;
        termios t = saved;
        cfmakeraw(&t);
        ready = tcsetattr(0, TCSAFLUSH, &t) == 0;
        enter();
    }
    ~Terminal() { leave(); if (ready) tcsetattr(0, TCSAFLUSH, &saved); }
    std::string key() {
        char c = 0;
        if (read(0, &c, 1) != 1) return "quit";
        switch (c) { case '\r': case '\n': return "enter"; case '\t': return "tab"; case 127: case 8: return "back"; case 3: case 4: return "quit"; default: break; }
        if (c == 27) {
            if (!more(50)) return "esc";
            std::string seq;
            while (seq.size() < 7 && more(20) && read(0, &c, 1) == 1) { seq += c; if (seq.size() > 1 && (c == '~' || (c >= 'A' && c <= 'Z'))) break; }
            static const Args names = {{"[A", "up"}, {"OA", "up"}, {"[B", "down"}, {"OB", "down"}, {"[5~", "pgup"}, {"[6~", "pgdn"}};
            return names.count(seq) ? names.at(seq) : "";
        }
        std::string text(1, c);
        const auto first = static_cast<unsigned char>(c);
        for (int extra = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0; extra > 0 && read(0, &c, 1) == 1; extra--) text += c;
        return text;
    }
    void measure() { winsize w{}; if (ioctl(1, TIOCGWINSZ, &w) == 0 && w.ws_col >= 40 && w.ws_row >= 8) { cols = w.ws_col; rows = w.ws_row; } }
private:
    termios saved{};
    static bool more(int ms) { pollfd p{0, POLLIN, 0}; return poll(&p, 1, ms) > 0; }
#endif
    void enter() const { if (ready) std::cout << "\033[?1049h\033[?25l\033[2J"; }
    void leave() const { if (ready) std::cout << "\033[?25h\033[?1049l" << std::flush; }
    Terminal(const Terminal &) = delete;
    Terminal &operator=(const Terminal &) = delete;
};

std::string fit(const std::string &s, int n) { return s.substr(0, utf8_prefix(s, static_cast<std::size_t>(std::max(n, 0)))); }
std::string pad(const std::string &s, int n) { const std::string t = fit(s, n); return t + std::string(static_cast<std::size_t>(n) - utf8_length(t), ' '); }

class App {
public:
    explicit App(Terminal &t) : term(t) {}

    void loop() {
        while (true) {
            draw();
            const std::string key = term.key();
            const int page = term.rows - 6;
            if (key == "quit" || key == "q") return;
            if (key == "esc") on_output = false;
            else if (key == "tab") on_output = !on_output && !out.empty();
            else if (key == "enter") start();
            const int step = key == "up" || key == "k" ? -1 : key == "down" || key == "j" ? 1 : key == "pgup" ? -page : key == "pgdn" ? page : 0;
            if (on_output) top = std::max(0, std::min(top + step, static_cast<int>(out.size()) - page));
            else if (step) { pick = std::clamp(pick + step, 0, static_cast<int>(commands().size()) - 1); out.clear(); top = 0; }
        }
    }

private:
    Terminal &term;
    int pick = 0, top = 0;
    std::vector<std::string> out;
    bool on_output = false;
    std::string prompt;

    void draw() {
        term.measure();
        const int body = term.rows - 3, right = std::max(10, term.cols - MENU - 3), first = std::max(0, pick - body + 1);
        const auto &all = commands();
        const Command &c = all[static_cast<std::size_t>(pick)];
        std::vector<std::string> detail = {BOLD + c.title + OFF, DIM + fit(c.help, right) + OFF, ""};
        if (out.empty()) detail.emplace_back("Press Enter to start.");
        for (std::size_t i = static_cast<std::size_t>(top); i < out.size(); i++) detail.push_back(fit(out[i], right));
        std::string b = "\033[H" + BAR + pad(std::string(" ") + APP_NAME + "  " + APP_TAGLINE, term.cols) + OFF;
        for (int y = 0; y < body; y++) {
            const auto i = static_cast<std::size_t>(first + y);
            const bool on = first + y == pick;
            b += "\r\n" + (on ? PICK : "") + pad(i < all.size() ? (on ? "> " : "  ") + all[i].title : "", MENU) + OFF + DIM + " | " + OFF + (static_cast<std::size_t>(y) < detail.size() ? detail[static_cast<std::size_t>(y)] : "") + "\033[K";
        }
        const std::string keys = on_output ? "Up/Down scroll   Esc back to the menu   q quit" : "Up/Down choose   Enter run   Tab result   q quit";
        b += "\r\n" + DIM + std::string(static_cast<std::size_t>(term.cols), '-') + OFF + "\r\n" + (prompt.empty() ? DIM + keys + OFF : prompt) + "\033[K";
        std::cout << b << std::flush;
    }
    std::optional<std::string> ask(const std::string &label, std::string text) {
        while (true) {
            const std::size_t n = utf8_length(text), room = static_cast<std::size_t>(std::max(8, term.cols - static_cast<int>(label.size()) - 4));
            prompt = PICK + label + ":" + OFF + " " + text.substr(n > room ? utf8_prefix(text, n - room) : 0) + "\033[7m \033[0m";
            draw();
            const std::string key = term.key();
            if (key == "enter" || key == "esc" || key == "quit") { prompt.clear(); return key == "enter" ? std::optional(text) : std::nullopt; }
            if (key == "back") text.resize(utf8_prefix(text, n ? n - 1 : 0));
            else if (utf8_length(key) == 1) text += key;
        }
    }
    void start() {
        const Command &c = commands()[static_cast<std::size_t>(pick)];
        std::string text;
        try {
            Args args;
            for (const auto &p : c.params) {
                const auto value = ask(p.label + (p.type == "choice" ? " (" + join(p.choices, "/") + ")" : p.type == "yesno" ? " (yes/no)" : p.type == "long" ? " (or @file)" : ""), p.fallback);
                if (!value) return;
                args[p.name] = p.type != "long" ? *value : starts_with(*value, "@") ? read_file(value->substr(1)) : replace_all(*value, "\\n", "\n");
            }
            prompt = "Working...";
            draw();
            text = run(c.id, args);
        } catch (const std::exception &e) { text = std::string("Error: ") + e.what(); }
        out = split(replace_all(replace_all(text, "\t", "    "), "\r", ""), '\n');
        if (out.empty()) out.emplace_back("Done.");
        prompt.clear();
        top = 0;
        on_output = true;
    }
};
} // namespace

int tui() {
    Terminal terminal;
    if (!terminal.ready) throw Problem("This program needs an interactive terminal.");
    App(terminal).loop();
    return 0;
}
