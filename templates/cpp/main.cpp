// Entry point of @@{app.name|comment}.
#include "util.hpp"

@@if kind.cli
int cli(int argc, char **argv);
@@elif kind.tui
int tui();
@@elif gui
int gui(int argc, char **argv);
@@else
int serve();
@@end

#include <cstdio>
#include <exception>

int main([[maybe_unused]] int argc, [[maybe_unused]] char **argv) {
    try {
@@if kind.cli
        return cli(argc, argv);
@@elif kind.tui
        return tui();
@@elif gui
        return gui(argc, argv);
@@else
        return serve();
@@end
    } catch (const std::exception &e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
