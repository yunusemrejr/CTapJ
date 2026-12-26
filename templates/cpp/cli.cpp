// cli.cpp - command line interface: <command> [values in order] [--name value].
#include "core.hpp"

#include <iomanip>
#include <iostream>
#ifdef _WIN32
#include <io.h>
#define isatty _isatty
#else
#include <unistd.h>
#endif

namespace {
const std::string PROG = "@@{app.slug}";

std::string paint(const std::string &text, const std::string &code) {
    static const bool on = isatty(1) && config("color", "auto") != "off";
    return on ? "\033[" + code + "m" + text + "\033[0m" : text;
}
void usage() {
    std::size_t width = 0;
    for (const auto &c : commands()) width = std::max(width, c.name.size() + 2);
    std::cout << paint(APP_NAME, "1;38;2;@@{brand.primary_rgb}") << ' ' << APP_VERSION << '\n' << APP_TAGLINE << "\n\nUsage: " << PROG << " <command> [values] [--option value]\n\nCommands:\n";
    for (const auto &c : commands()) std::cout << "  " << paint(c.name + std::string(width - c.name.size(), ' '), "1") << c.help << '\n';
    std::cout << "\nRun '" << PROG << " <command> --help' for the options of a command.\nLong text can come from a file (@name.txt) or from standard input (-).\n";
}
void command_help(const Command &c) {
    std::cout << paint(c.name, "1") << ": " << c.help << '\n' << (c.params.empty() ? "" : "\nOptions:\n");
    for (const auto &p : c.params)
        std::cout << "  --" << std::left << std::setw(12) << p.name << ' ' << p.label << (p.type == "choice" ? " one of " + join(p.choices, ", ") : p.type == "yesno" ? " (yes or no)" : "") << (p.fallback.empty() ? "" : " [default: " + p.fallback + "]") << '\n';
}
std::string read_stdin() { return {std::istreambuf_iterator<char>(std::cin), {}}; }

int fail(int code, const std::string &message) {
    std::cerr << message << '\n';
    return code;
}
} // namespace

int cli(int argc, char **argv) {
    std::vector<std::string> words(argv + 1, argv + argc);
    const std::string first = words.empty() ? "--help" : words[0];
    if (first == "-h" || first == "--help" || first == "help") { usage(); return 0; }
    if (first == "-v" || first == "--version") { std::cout << APP_NAME << ' ' << APP_VERSION << '\n' << APP_AUTHOR << '\n'; return 0; }
    const Command *c = find_command(first);
    if (!c) return fail(2, "Unknown command: " + first + ". Run '" + PROG + " --help' to see all commands.");
    Args args;
    try {
        for (std::size_t i = 1; i < words.size(); i++) {
            std::string value = words[i];
            if (value == "-h" || value == "--help") { command_help(*c); return 0; }
            auto p = c->params.begin();
            if (starts_with(value, "--") && value.size() > 2) {
                const auto eq = value.find('=');
                const std::string name = replace_all(value.substr(2, eq == value.npos ? eq : eq - 2), "-", "_"), next = i + 1 < words.size() ? words[i + 1] : "";
                p = std::find_if(p, c->params.end(), [&](const Param &x) { return x.name == name; });
                if (p == c->params.end()) return fail(2, "Unknown option: --" + name);
                const bool flag = p->type == "yesno" && next != "yes" && next != "no";
                if (eq == value.npos && !flag) i++;
                value = eq != value.npos ? value.substr(eq + 1) : flag ? "yes" : next;
            } else {
                p = std::find_if(p, c->params.end(), [&](const Param &x) { return !args.count(x.name); });
                if (p == c->params.end()) return fail(2, "Too many values: " + value);
            }
            if (p->type == "long" && value == "-") value = read_stdin();
            else if (p->type == "long" && starts_with(value, "@")) value = read_file(value.substr(1));
            args[p->name] = value;
        }
        // Piped input feeds the first parameter when it is a long one and was not given.
        if (!c->params.empty() && c->params[0].type == "long" && !args.count(c->params[0].name) && !isatty(0)) args[c->params[0].name] = read_stdin();
        const std::string out = run(c->id, args);
        std::cout << out << (!out.empty() && out.back() == '\n' ? "" : "\n") << std::flush;
        return 0;
    } catch (const std::exception &e) {
        return fail(1, (isatty(2) ? "\033[1;31mError: \033[0m" : "Error: ") + std::string(e.what()));
    }
}
