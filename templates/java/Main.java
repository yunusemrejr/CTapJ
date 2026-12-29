package app;

/** Entry point of @@{app.name|comment}. Start it with ./run.sh or: java -jar dist/@@{app.slug}.jar */
public final class Main {
    static final String NAME = "@@{app.name|json}";
    static final String TAGLINE = "@@{app.tagline|json}";
    static final String VERSION = "@@{app.version|json}";
    static final String AUTHOR = "@@{app.author|json}";

    private Main() {}

    public static void main(String[] args) throws Exception {
@@if kind.cli
        System.exit(Cli.run(args));
@@elif kind.tui
        System.exit(Tui.run());
@@elif gui
        Gui.open();
@@else
        Server.start();
@@end
    }
}
