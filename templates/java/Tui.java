package app;

import java.io.IOException;
import java.io.InputStream;
import java.io.PrintStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.Scanner;

/** Full-screen terminal interface. Uses ANSI escape codes and the system's stty command. */
final class Tui {
    private static final String BAR = "\033[48;2;@@{brand.primary_rgb}m\033[38;2;@@{brand.on_primary_rgb}m", PICK = "\033[1;38;2;@@{brand.accent_rgb}m";
    private static final String DIM = "\033[2m", BOLD = "\033[1m", OFF = "\033[0m";
    private static final int MENU = 28;

    private final InputStream in = System.in;
    private final PrintStream screen = new PrintStream(System.out, false, StandardCharsets.UTF_8);
    private int pick, top, cols = 80, rows = 24;
    private List<String> out = List.of();
    private boolean onOutput;
    private String prompt = "";

    private static String stty(String args) {
        try {
            Process p = new ProcessBuilder("sh", "-c", "stty " + args + " </dev/tty").redirectError(ProcessBuilder.Redirect.DISCARD).start();
            String text = new String(p.getInputStream().readAllBytes(), StandardCharsets.UTF_8).strip();
            return p.waitFor() == 0 ? text : null;
        } catch (IOException | InterruptedException e) {
            return null;
        }
    }

    private String key() throws IOException {
        int b = in.read();
        switch (b) {
            case -1, 3, 4: return "quit";
            case '\r', '\n': return "enter";
            case '\t': return "tab";
            case 127, 8: return "back";
            default: break;
        }
        if (b == 27) {
            long until = System.currentTimeMillis() + 50;
            while (in.available() == 0 && System.currentTimeMillis() < until) Thread.onSpinWait();
            if (in.available() == 0) return "esc";
            StringBuilder seq = new StringBuilder();
            do seq.append((char) in.read()); while (seq.length() < 8 && !(seq.length() > 1 && (Character.isLetter(seq.charAt(seq.length() - 1)) || seq.charAt(seq.length() - 1) == '~')));
            return switch (seq.toString()) { case "[A", "OA" -> "up"; case "[B", "OB" -> "down"; case "[5~" -> "pgup"; case "[6~" -> "pgdn"; default -> ""; };
        }
        int more = b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : b >= 0xC0 ? 1 : 0;
        byte[] buf = new byte[more + 1];
        buf[0] = (byte) b;
        if (more > 0) in.readNBytes(buf, 1, more);
        return new String(buf, StandardCharsets.UTF_8);
    }

    private static String fit(String s, int n) { return s.length() > n ? s.substring(0, n) : s; }
    private static String pad(String s, int n) { s = fit(s, n); return s + " ".repeat(n - s.length()); }

    private void draw() {
        String size = stty("size");
        if (size != null && size.matches("\\d+ \\d+")) { rows = Integer.parseInt(size.split(" ")[0]); cols = Integer.parseInt(size.split(" ")[1]); }
        int body = rows - 3, right = Math.max(10, cols - MENU - 3), first = Math.max(0, pick - body + 1);
        Core.Command c = Core.COMMANDS.get(pick);
        List<String> detail = new ArrayList<>(List.of(BOLD + c.title() + OFF, DIM + fit(c.help(), right) + OFF, ""));
        if (out.isEmpty()) detail.add("Press Enter to start.");
        for (int i = top; i < out.size() && detail.size() < body; i++) detail.add(fit(out.get(i), right));
        StringBuilder b = new StringBuilder("\033[H" + BAR + pad(" " + Main.NAME + "  " + Main.TAGLINE, cols) + OFF);
        for (int y = 0; y < body; y++) {
            int i = first + y;
            boolean on = i == pick;
            String left = i < Core.COMMANDS.size() ? (on ? "> " : "  ") + Core.COMMANDS.get(i).title() : "";
            b.append("\r\n").append(on ? PICK : "").append(pad(left, MENU)).append(OFF + DIM + " | " + OFF).append(y < detail.size() ? detail.get(y) : "").append("\033[K");
        }
        String keys = onOutput ? "Up/Down scroll   Esc back to the menu   q quit" : "Up/Down choose   Enter run   Tab result   q quit";
        b.append("\r\n" + DIM).append("-".repeat(cols)).append(OFF + "\r\n").append(prompt.isEmpty() ? DIM + keys + OFF : prompt).append("\033[K");
        screen.print(b);
        screen.flush();
    }

    private String ask(String label, String text) throws IOException {
        while (true) {
            int room = Math.max(8, cols - label.length() - 4);
            prompt = PICK + label + ":" + OFF + " " + text.substring(Math.max(0, text.length() - room)) + "\033[7m \033[0m";
            draw();
            String key = key();
            if (key.equals("enter")) return text;
            if (key.equals("esc") || key.equals("quit")) return null;
            if (key.equals("back")) text = text.isEmpty() ? text : text.substring(0, text.offsetByCodePoints(text.length(), -1));
            else if (key.codePointCount(0, key.length()) == 1) text += key;
        }
    }

    private void start() throws IOException {
        Core.Command c = Core.COMMANDS.get(pick);
        Map<String, String> args = new HashMap<>();
        for (Core.Param p : c.params()) {
            String hint = switch (p.type()) { case "choice" -> " (" + String.join("/", p.choices()) + ")"; case "yesno" -> " (yes/no)"; case "long" -> " (or @file)"; default -> ""; };
            String value = ask(p.label() + hint, p.fallback());
            prompt = "";
            if (value == null) return;
            if (p.type().equals("long") && value.startsWith("@")) {
                try { value = Files.readString(Path.of(value.substring(1))); } catch (IOException e) { out = List.of("Cannot read " + value.substring(1)); return; }
            } else if (p.type().equals("long")) value = value.replace("\\n", "\n");
            args.put(p.name(), value);
        }
        prompt = "Working...";
        draw();
        String text;
        try { text = Core.run(c.id(), args); } catch (Exception e) { text = "Error: " + e.getMessage(); }
        out = text.replace("\t", "    ").lines().toList();
        prompt = "";
        top = 0;
        onOutput = true;
    }

    private void loop() throws IOException {
        while (true) {
            draw();
            String key = key();
            int page = rows - 6, step = 0;
            switch (key) {
                case "quit", "q" -> { return; }
                case "esc" -> onOutput = false;
                case "tab" -> onOutput = !onOutput && !out.isEmpty();
                case "enter" -> start();
                case "up", "k" -> step = -1;
                case "down", "j" -> step = 1;
                case "pgup" -> step = -page;
                case "pgdn" -> step = page;
                default -> { }
            }
            if (onOutput) top = Math.max(0, Math.min(top + step, out.size() - page));
            else if (step != 0) { pick = Math.max(0, Math.min(pick + step, Core.COMMANDS.size() - 1)); out = List.of(); top = 0; }
        }
    }

    static int run() throws IOException {
        String saved = stty("-g");
        if (saved == null || stty("raw -echo") == null) return plain();
        Tui t = new Tui();
        t.screen.print("\033[?1049h\033[?25l\033[2J");
        try {
            t.loop();
        } finally {
            stty(saved);
            t.screen.print("\033[?25h\033[?1049l");
            t.screen.flush();
        }
        return 0;
    }

    /** A numbered menu for terminals without stty, like the Windows console. */
    private static int plain() {
        Scanner in = new Scanner(System.in, StandardCharsets.UTF_8);
        while (true) {
            System.out.println("\n" + Main.NAME);
            for (int i = 0; i < Core.COMMANDS.size(); i++) System.out.printf("%3d  %s%n", i + 1, Core.COMMANDS.get(i).title());
            System.out.print("Number, or q to quit: ");
            String line = in.hasNextLine() ? in.nextLine().strip() : "q";
            if (line.equals("q")) return 0;
            int n = line.matches("\\d{1,4}") ? Integer.parseInt(line) : 0;
            if (n < 1 || n > Core.COMMANDS.size()) continue;
            Core.Command c = Core.COMMANDS.get(n - 1);
            Map<String, String> args = new HashMap<>();
            for (Core.Param p : c.params()) {
                System.out.print(p.label() + " [" + p.fallback() + "]: ");
                String v = in.hasNextLine() ? in.nextLine() : "";
                if (!v.isEmpty()) args.put(p.name(), v.replace("\\n", "\n"));
            }
            try { System.out.println(Core.run(c.id(), args)); } catch (Exception e) { System.out.println("Error: " + e.getMessage()); }
        }
    }
}
