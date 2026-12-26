/* cli.c - command line interface: <command> [values in order] [--name value]. */
#include "core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#define isatty _isatty
#else
#include <unistd.h>
#endif

#define PROG "@@{app.slug}"
#define PRIMARY "1;38;2;@@{brand.primary_rgb}"

static void paint(FILE *f, const char *text, const char *code, int width) {
    bool color = isatty(f == stdout ? 1 : 2) && strcmp(config("color", "auto"), "off");
    if (color) fprintf(f, "\033[%sm%-*s\033[0m", code, width, text); else fprintf(f, "%-*s", width, text);
}
static void usage(void) {
    int width = 0;
    for (int i = 0; i < command_count; i++) if ((int)strlen(commands[i].name) + 2 > width) width = (int)strlen(commands[i].name) + 2;
    paint(stdout, APP_NAME, PRIMARY, 0);
    printf(" %s\n%s\n\nUsage: %s <command> [values] [--option value]\n\nCommands:\n", APP_VERSION, APP_TAGLINE, PROG);
    for (int i = 0; i < command_count; i++) {
        fputs("  ", stdout);
        paint(stdout, commands[i].name, "1", width);
        puts(commands[i].help);
    }
    printf("\nRun '%s <command> --help' for the options of a command.\nLong text can come from a file (@name.txt) or from standard input (-).\n", PROG);
}
static void command_help(const Command *c) {
    paint(stdout, c->name, "1", 0);
    printf(": %s\n%s", c->help, c->params[0].name ? "\nOptions:\n" : "");
    for (const Param *p = c->params; p->name; p++) {
        printf("  --%-12s %s", p->name, p->label);
        if (!strcmp(p->type, "choice")) printf(" one of %s", p->choices);
        if (!strcmp(p->type, "yesno")) fputs(" (yes or no)", stdout);
        if (*p->fallback) printf(" [default: %s]", p->fallback);
        putchar('\n');
    }
}
static char *read_stdin(void) {
    Buf b = {0};
    char part[65536];
    for (size_t n; (n = fread(part, 1, sizeof part, stdin)) > 0;) buf_add(&b, part, n);
    return buf_take(&b);
}

int cli(int argc, char **argv) {
    const char *first = argc > 1 ? argv[1] : "--help";
    if (!strcmp(first, "-h") || !strcmp(first, "--help") || !strcmp(first, "help")) { usage(); return 0; }
    if (!strcmp(first, "-v") || !strcmp(first, "--version")) { printf("%s %s\n%s\n", APP_NAME, APP_VERSION, APP_AUTHOR); return 0; }
    const Command *c = find_command(first);
    if (!c) { fprintf(stderr, "Unknown command: %s. Run '%s --help' to see all commands.\n", first, PROG); return 2; }
    Args args = {0};
    int code = 0;
    for (int i = 2; i < argc && !code; i++) {
        const char *word = argv[i], *value = word;
        const Param *p = c->params;
        if (!strcmp(word, "-h") || !strcmp(word, "--help")) { command_help(c); args_free(&args); return 0; }
        if (starts_with(word, "--") && word[2]) {
            char name[64];
            const char *eq = strchr(word, '=');
            snprintf(name, sizeof name, "%.*s", (int)(eq ? eq - word - 2 : 60), word + 2);
            for (char *q = name; *q; q++) if (*q == '-') *q = '_';
            while (p->name && strcmp(p->name, name)) p++;
            if (!p->name) { fprintf(stderr, "Unknown option: --%s\n", name); code = 2; break; }
            const char *next = i + 1 < argc ? argv[i + 1] : "";
            bool flag = !strcmp(p->type, "yesno") && strcmp(next, "yes") && strcmp(next, "no");
            value = eq ? eq + 1 : flag ? "yes" : next;
            if (!eq && !flag) i++;
        } else {
            while (p->name && args_has(&args, p->name)) p++;
            if (!p->name) { fprintf(stderr, "Too many values: %s\n", word); code = 2; break; }
        }
        char *loaded = NULL;
        if (!strcmp(p->type, "long") && !strcmp(value, "-")) loaded = read_stdin();
        else if (!strcmp(p->type, "long") && *value == '@' && !(loaded = read_file(value + 1, NULL))) { fprintf(stderr, "Cannot read %s\n", value + 1); code = 1; break; }
        args_set(&args, p->name, loaded ? loaded : value);
        free(loaded);
    }
    /* Piped input feeds the first parameter when it is a long one and was not given. */
    const Param *p = c->params;
    if (!code && p->name && !strcmp(p->type, "long") && !args_has(&args, p->name) && !isatty(0)) {
        char *text = read_stdin();
        args_set(&args, p->name, text);
        free(text);
    }
    if (!code) {
        char *error = NULL, *out = run(c->id, &args, &error);
        if (out) {
            size_t n = strlen(out);
            fputs(out, stdout);
            if (!n || out[n - 1] != '\n') putchar('\n');
        } else {
            paint(stderr, "Error: ", "1;31", 0);
            fprintf(stderr, "%s\n", error ? error : "something went wrong");
            code = 1;
        }
        free(out);
        free(error);
    }
    args_free(&args);
    return code;
}
