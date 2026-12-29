/* Entry point of @@{app.name|comment}. */
@@if kind.cli
int cli(int argc, char **argv);
@@elif kind.tui
int tui(void);
@@elif gui
int gui(int argc, char **argv);
@@else
int serve(void);
@@end

int main(int argc, char **argv) {
@@if kind.cli
    return cli(argc, argv);
@@elif kind.tui
    (void)argc;
    (void)argv;
    return tui();
@@elif gui
    return gui(argc, argv);
@@else
    (void)argc;
    (void)argv;
    return serve();
@@end
}
