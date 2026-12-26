package app;

import java.io.IOException;
import java.io.PrintStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Command line interface: &lt;command&gt; [values in order] [--name value]. */
final class Cli {
    private static final String PROG = "@@{app.slug}";
    private static final boolean COLOR = System.console() != null && System.getenv("TERM") != null && !Config.get("color", "auto").equals("off");

    private Cli() {}

    private static String paint(String text, String code) { return COLOR ? "\033[" + code + "m" + text + "\033[0m" : text; }

    private static String usage() {
        int width = Core.COMMANDS.stream().mapToInt(c -> c.name().length()).max().orElse(0) + 2;
        StringBuilder b = new StringBuilder(paint(Main.NAME, "1;38;2;@@{brand.primary_rgb}") + " " + Main.VERSION + "\n" + Main.TAGLINE + "\n\nUsage: " + PROG + " <command> [values] [--option value]\n\nCommands:\n");
        for (Core.Command c : Core.COMMANDS) b.append("  ").append(paint(c.name() + " ".repeat(width - c.name().length()), "1")).append(c.help()).append('\n');
        return b + "\nRun '" + PROG + " <command> --help' for the options of a command.\nLong text can come from a file (@name.txt) or from standard input (-).";
    }

    private static String commandHelp(Core.Command c) {
        StringBuilder b = new StringBuilder(paint(c.name(), "1") + ": " + c.help() + (c.params().length > 0 ? "\n\nOptions:" : ""));
        for (Core.Param p : c.params()) {
            b.append(String.format("%n  --%-12s %s", p.name(), p.label()));
            if (p.type().equals("choice")) b.append(" one of ").append(String.join(", ", p.choices()));
            if (p.type().equals("yesno")) b.append(" (yes or no)");
            if (!p.fallback().isEmpty()) b.append(" [default: ").append(p.fallback()).append(']');
        }
        return b.toString();
    }

    private static String stdin() throws IOException { return new String(System.in.readAllBytes(), StandardCharsets.UTF_8); }

    private static int fail(int code, String message) {
        System.err.println(message);
        return code;
    }

    static int run(String[] argv) {
        System.setOut(new PrintStream(System.out, true, StandardCharsets.UTF_8));
        System.setErr(new PrintStream(System.err, true, StandardCharsets.UTF_8));
        String first = argv.length == 0 ? "--help" : argv[0];
        if (List.of("-h", "--help", "help").contains(first)) { System.out.println(usage()); return 0; }
        if (List.of("-v", "--version").contains(first)) { System.out.println(Main.NAME + " " + Main.VERSION + "\n" + Main.AUTHOR); return 0; }
        Core.Command c = Core.COMMANDS.stream().filter(x -> x.name().equals(first) || x.id().equals(first)).findFirst().orElse(null);
        if (c == null) return fail(2, "Unknown command: " + first + ". Run '" + PROG + " --help' to see all commands.");
        Map<String, String> args = new HashMap<>();
        List<String> rest = new ArrayList<>(Arrays.asList(argv).subList(1, argv.length));
        List<Core.Param> params = List.of(c.params());
        try {
            while (!rest.isEmpty()) {
                String word = rest.remove(0), value = word;
                if (word.equals("-h") || word.equals("--help")) { System.out.println(commandHelp(c)); return 0; }
                Core.Param p;
                if (word.startsWith("--") && word.length() > 2) {
                    int eq = word.indexOf('=');
                    String name = word.substring(2, eq < 0 ? word.length() : eq).replace('-', '_');
                    p = params.stream().filter(x -> x.name().equals(name)).findFirst().orElse(null);
                    if (p == null) return fail(2, "Unknown option: --" + name);
                    boolean flag = p.type().equals("yesno") && (rest.isEmpty() || !rest.get(0).matches("yes|no"));
                    value = eq >= 0 ? word.substring(eq + 1) : flag ? "yes" : rest.isEmpty() ? "" : rest.remove(0);
                } else {
                    p = params.stream().filter(x -> !args.containsKey(x.name())).findFirst().orElse(null);
                    if (p == null) return fail(2, "Too many values: " + word);
                }
                if (p.type().equals("long") && value.equals("-")) value = stdin();
                else if (p.type().equals("long") && value.startsWith("@")) value = Files.readString(Path.of(value.substring(1)));
                args.put(p.name(), value);
            }
            // Piped input feeds the first parameter when it is a long one and was not given.
            if (!params.isEmpty() && params.get(0).type().equals("long") && !args.containsKey(params.get(0).name()) && System.console() == null) args.put(params.get(0).name(), stdin());
            String out = Core.run(c.id(), args);
            System.out.print(out.endsWith("\n") ? out : out + "\n");
            System.out.flush();
            return 0;
        } catch (Exception e) {
            return fail(1, paint("Error: ", "1;31") + (e.getMessage() == null ? e.toString() : e.getMessage()));
        }
    }
}
