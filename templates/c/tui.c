/* tui.c - full-screen terminal interface. Uses only ANSI escape codes. */
#ifndef _WIN32
#define _GNU_SOURCE
#endif
#include "core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

#define BAR  "\033[48;2;@@{brand.primary_rgb}m\033[38;2;@@{brand.on_primary_rgb}m"
#define PICK "\033[1;38;2;@@{brand.accent_rgb}m"
#define DIM  "\033[2m"
#define BOLD "\033[1m"
#define OFF  "\033[0m"
enum { MENU = 28 };
enum { KEY_ENTER = -1, KEY_ESC = -2, KEY_TAB = -3, KEY_BACK = -4, KEY_QUIT = -5, KEY_UP = -6, KEY_DOWN = -7, KEY_PGUP = -8, KEY_PGDN = -9, KEY_NONE = 0 };

static struct { int pick, top, cols, rows; List out; bool on_output; char *prompt; } ui = {.cols = 80, .rows = 24};

/* ---- terminal ----------------------------------------------------------------------------------- */
#ifdef _WIN32
static DWORD saved_mode;
static bool raw_mode(bool on) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    SetConsoleOutputCP(CP_UTF8);
    if (on) { if (!GetConsoleMode(h, &saved_mode)) return false; return SetConsoleMode(h, saved_mode | 4) != 0; }
    return SetConsoleMode(h, saved_mode) != 0;
}
static int read_key(char text[8]) {
    int c = _getch();
    *text = 0;
    if (c == 0 || c == 224) { switch (_getch()) { case 72: return KEY_UP; case 80: return KEY_DOWN; case 73: return KEY_PGUP; case 81: return KEY_PGDN; default: return KEY_NONE; } }
    switch (c) { case 13: return KEY_ENTER; case 27: return KEY_ESC; case 9: return KEY_TAB; case 8: return KEY_BACK; case 3: return KEY_QUIT; default: break; }
    text[0] = (char)c;
    text[1] = 0;
    return c;
}
static void window_size(void) {
    CONSOLE_SCREEN_BUFFER_INFO i;
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &i)) { ui.cols = i.srWindow.Right - i.srWindow.Left + 1; ui.rows = i.srWindow.Bottom - i.srWindow.Top + 1; }
}
#else
static struct termios saved_mode;
static bool raw_mode(bool on) {
    if (!on) return tcsetattr(0, TCSAFLUSH, &saved_mode) == 0;
    if (tcgetattr(0, &saved_mode) != 0) return false;
    struct termios t = saved_mode;
    cfmakeraw(&t);
    return tcsetattr(0, TCSAFLUSH, &t) == 0;
}
static bool more_input(int ms) {
    struct pollfd p = {.fd = 0, .events = POLLIN};
    return poll(&p, 1, ms) > 0;
}
/* Returns a KEY_ code, or the first byte of a typed character with its text. */
static int read_key(char text[8]) {
    unsigned char c;
    *text = 0;
    if (read(0, &c, 1) != 1) return KEY_QUIT;
    switch (c) { case '\r': case '\n': return KEY_ENTER; case '\t': return KEY_TAB; case 127: case 8: return KEY_BACK; case 3: case 4: return KEY_QUIT; default: break; }
    if (c == 27) {
        char seq[8] = "";
        if (!more_input(50)) return KEY_ESC;
        for (int n = 0; n < 7 && more_input(20) && read(0, seq + n, 1) == 1; n++) if (n && (seq[n] == '~' || (seq[n] >= 'A' && seq[n] <= 'Z'))) break;
        static const struct { const char *s; int key; } keys[] = {{"[A", KEY_UP}, {"OA", KEY_UP}, {"[B", KEY_DOWN}, {"OB", KEY_DOWN}, {"[5~", KEY_PGUP}, {"[6~", KEY_PGDN}};
        for (int i = 0; i < 6; i++) if (!strcmp(keys[i].s, seq)) return keys[i].key;
        return KEY_NONE;
    }
    int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    text[0] = (char)c;
    for (int i = 1; i <= extra; i++) if (read(0, text + i, 1) != 1) break;
    text[extra + 1] = 0;
    return c;
}
static void window_size(void) {
    struct winsize w;
    if (ioctl(1, TIOCGWINSZ, &w) == 0 && w.ws_col >= 40 && w.ws_row >= 8) { ui.cols = w.ws_col; ui.rows = w.ws_row; }
}
#endif

/* ---- drawing -------------------------------------------------------------------------------------- */
static void put_padded(Buf *b, const char *s, int width) {
    size_t n = utf8_length(s), w = (size_t)width;
    buf_add(b, s, utf8_prefix(s, w));
    for (size_t i = n; i < w; i++) buf_putc(b, ' ');
}
static void draw(void) {
    window_size();
    int body = ui.rows - 3, right = ui.cols - MENU - 3, first = ui.pick - body + 1 > 0 ? ui.pick - body + 1 : 0;
    const Command *c = &commands[ui.pick];
    Buf b = {0};
    buf_puts(&b, "\033[H" BAR);
    put_padded(&b, " " APP_NAME "  " APP_TAGLINE, ui.cols);
    buf_puts(&b, OFF);
    for (int y = 0; y < body; y++) {
        int i = first + y;
        char left[256] = "";
        if (i < command_count) snprintf(left, sizeof left, "%c %s", i == ui.pick ? '>' : ' ', commands[i].title);
        buf_puts(&b, i == ui.pick ? "\r\n" PICK : "\r\n");
        put_padded(&b, left, MENU);
        buf_puts(&b, OFF DIM " | " OFF);
        const char *text = y == 0 ? c->title : y == 1 ? c->help : y == 2 ? "" : !ui.out.n ? (y == 3 ? "Press Enter to start." : "") : (size_t)(ui.top + y - 3) < ui.out.n ? ui.out.v[ui.top + y - 3] : "";
        buf_printf(&b, "%s%.*s%s\033[K", y == 0 ? BOLD : y == 1 ? DIM : "", (int)utf8_prefix(text, (size_t)(right > 10 ? right : 10)), text, OFF);
    }
    buf_puts(&b, "\r\n" DIM);
    for (int i = 0; i < ui.cols; i++) buf_putc(&b, '-');
    buf_puts(&b, OFF "\r\n");
    if (ui.prompt) buf_puts(&b, ui.prompt); else buf_printf(&b, DIM "%s" OFF, ui.on_output ? "Up/Down scroll   Esc back to the menu   q quit" : "Up/Down choose   Enter run   Tab result   q quit");
    buf_puts(&b, "\033[K");
    fwrite(b.p, 1, b.n, stdout);
    fflush(stdout);
    free(b.p);
}
static void set_prompt(const char *text) {
    free(ui.prompt);
    ui.prompt = text ? dup_text(text) : NULL;
}

/* ---- running a command ---------------------------------------------------------------------------- */
/* Edits one line at the bottom. Returns NULL when the user pressed Esc. */
static char *ask(const char *label, const char *hint, const char *start) {
    Buf text = {0};
    buf_puts(&text, start);
    for (;;) {
        size_t n = utf8_length(text.p), room = (size_t)(ui.cols > 60 ? ui.cols - (int)strlen(label) - (int)strlen(hint) - 6 : 20);
        Buf p = {0};
        buf_printf(&p, PICK "%s%s:" OFF " %s\033[7m \033[0m", label, hint, text.p + (n > room ? utf8_prefix(text.p, n - room) : 0));
        set_prompt(p.p);
        free(p.p);
        draw();
        char typed[8];
        int key = read_key(typed);
        if (key == KEY_ENTER) { set_prompt(NULL); return buf_take(&text); }
        if (key == KEY_ESC || key == KEY_QUIT) { set_prompt(NULL); free(text.p); return NULL; }
        if (key == KEY_BACK && n) { text.n = utf8_prefix(text.p, n - 1); text.p[text.n] = 0; }
        else if (*typed) buf_puts(&text, typed);
    }
}
static void show(const char *text) {
    list_free(&ui.out);
    for (const char *p = text; *p;) {
        size_t n = strcspn(p, "\n");
        char *line = dup_part(p, n), *wide = replace_all(line, "\t", "    ", NULL);
        free(line);
        list_add(&ui.out, wide);
        p += n + (p[n] == '\n');
    }
    if (!ui.out.n) list_add(&ui.out, dup_text("Done."));
    ui.top = 0;
}
static void start(void) {
    const Command *c = &commands[ui.pick];
    Args args = {0};
    for (const Param *p = c->params; p->name; p++) {
        char hint[128] = "";
        bool longer = !strcmp(p->type, "long");
        if (!strcmp(p->type, "choice")) snprintf(hint, sizeof hint, " (%s)", p->choices);
        else if (!strcmp(p->type, "yesno")) snprintf(hint, sizeof hint, " (yes/no)");
        else if (longer) snprintf(hint, sizeof hint, " (or @file)");
        char *value = ask(p->label, hint, p->fallback);
        if (!value) { args_free(&args); return; }
        if (longer) {
            char *loaded = *value == '@' ? read_file(value + 1, NULL) : replace_all(value, "\\n", "\n", NULL);
            if (!loaded) { show("This file cannot be read."); free(value); args_free(&args); return; }
            free(value);
            value = loaded;
        }
        args_set(&args, p->name, value);
        free(value);
    }
    set_prompt("Working...");
    draw();
    char *error = NULL, *out = run(c->id, &args, &error);
    if (!out) { Buf b = {0}; buf_printf(&b, "Error: %s", error ? error : "?"); out = buf_take(&b); }
    show(out);
    free(out);
    free(error);
    args_free(&args);
    set_prompt(NULL);
    ui.on_output = true;
}

int tui(void) {
    if (!isatty(0) || !isatty(1) || !raw_mode(true)) {
        fputs("This program needs an interactive terminal.\n", stderr);
        return 1;
    }
    fputs("\033[?1049h\033[?25l\033[2J", stdout);
    for (;;) {
        draw();
        char typed[8];
        int key = read_key(typed), page = ui.rows - 6, step = 0;
        if (key == KEY_QUIT || key == 'q') break;
        if (key == KEY_ESC) ui.on_output = false;
        else if (key == KEY_TAB) ui.on_output = !ui.on_output && ui.out.n;
        else if (key == KEY_ENTER) start();
        else step = key == KEY_UP || key == 'k' ? -1 : key == KEY_DOWN || key == 'j' ? 1 : key == KEY_PGUP ? -page : key == KEY_PGDN ? page : 0;
        int *at = ui.on_output ? &ui.top : &ui.pick, last = ui.on_output ? (int)ui.out.n - page : command_count - 1;
        *at = *at + step > last ? last : *at + step;
        if (*at < 0) *at = 0;
        if (step && !ui.on_output) { list_free(&ui.out); ui.top = 0; }
    }
    raw_mode(false);
    fputs("\033[?25h\033[?1049l", stdout);
    list_free(&ui.out);
    return 0;
}
