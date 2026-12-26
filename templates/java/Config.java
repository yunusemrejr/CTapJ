package app;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.HashMap;
import java.util.Locale;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Settings from @@{cfg.file}, overridable with environment variables (port -> APP_PORT).
 * The reader understands flat JSON, YAML, TOML, INI and .env files, so the format can
 * change without new libraries.
 */
final class Config {
    static final Path ROOT = Path.of(System.getProperty("app.root", "."));
    static final Path DATA = Path.of(System.getenv().getOrDefault("APP_DATA_DIR", ROOT.resolve("data").toString()));
    private static final Pattern LINE = Pattern.compile("^[\"']?([\\w.-]+)[\"']?\\s*[:=]\\s*(.*)$");
    private static final Map<String, String> VALUES = load();

    private Config() {}

    private static Map<String, String> load() {
        try {
            return parse(Files.readString(ROOT.resolve("@@{cfg.file}")));
        } catch (IOException e) {
            return Map.of();
        }
    }

    static Map<String, String> parse(String text) {
        Map<String, String> values = new HashMap<>();
        for (String raw : text.split("\\R")) {
            String line = raw.strip().replaceAll(",$", "");
            Matcher m = LINE.matcher(line);
            if (m.matches() && !line.startsWith("//")) values.put(m.group(1).toLowerCase(Locale.ROOT), m.group(2).replaceAll("^[\"']|[\"']$", ""));
        }
        return values;
    }

    static String get(String key, String fallback) {
        String env = System.getenv("APP_" + key.toUpperCase(Locale.ROOT));
        return env != null ? env : VALUES.getOrDefault(key, fallback);
    }
}
