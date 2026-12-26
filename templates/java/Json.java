package app;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * A small JSON reader and writer. Objects become ordered maps, arrays become lists, and
 * numbers keep their exact text ({@link Num}), so nothing is rounded on the way through.
 */
final class Json {
    /** A number exactly as it was written. */
    record Num(String raw) {
        double value() { return Double.parseDouble(raw); }
        @Override public String toString() { return raw; }
    }

    private final String s;
    private int i;

    private Json(String s) { this.s = s; }

    static Object parse(String text) {
        Json p = new Json(text);
        Object v = p.value();
        p.space();
        if (p.i < text.length()) throw p.error("extra text after the end");
        return v;
    }

    private IllegalArgumentException error(String what) {
        int line = 1, col = 1;
        for (int k = 0; k < Math.min(i, s.length()); k++) if (s.charAt(k) == '\n') { line++; col = 1; } else col++;
        return new IllegalArgumentException("Line " + line + ", column " + col + ": " + what);
    }

    private void space() { while (i < s.length() && " \t\r\n".indexOf(s.charAt(i)) >= 0) i++; }

    private char next() {
        space();
        if (i >= s.length()) throw error("the text ends too early");
        return s.charAt(i);
    }

    private void expect(char c) {
        if (next() != c) throw error("expected " + c);
        i++;
    }

    private Object value() {
        char c = next();
        if (c == '{') {
            Map<String, Object> map = new LinkedHashMap<>();
            i++;
            if (next() == '}') { i++; return map; }
            while (true) {
                if (next() != '"') throw error("expected a name in double quotes");
                String key = string();
                expect(':');
                map.put(key, value());
                if (next() == '}') { i++; return map; }
                expect(',');
            }
        }
        if (c == '[') {
            List<Object> list = new ArrayList<>();
            i++;
            if (next() == ']') { i++; return list; }
            while (true) {
                list.add(value());
                if (next() == ']') { i++; return list; }
                expect(',');
            }
        }
        if (c == '"') return string();
        if (s.startsWith("true", i)) { i += 4; return true; }
        if (s.startsWith("false", i)) { i += 5; return false; }
        if (s.startsWith("null", i)) { i += 4; return null; }
        int start = i;
        while (i < s.length() && "+-0123456789.eE".indexOf(s.charAt(i)) >= 0) i++;
        String raw = s.substring(start, i);
        if (!raw.matches("-?(0|[1-9]\\d*)(\\.\\d+)?([eE][+-]?\\d+)?")) { i = start; throw error("unexpected text"); }
        return new Num(raw);
    }

    private String string() {
        StringBuilder b = new StringBuilder();
        for (i++; i < s.length(); i++) {
            char c = s.charAt(i);
            if (c == '"') { i++; return b.toString(); }
            if (c < ' ') throw error("line breaks are not allowed inside a string");
            if (c != '\\') { b.append(c); continue; }
            if (++i >= s.length()) break;
            c = s.charAt(i);
            int k = "\"\\/bfnrt".indexOf(c);
            if (k >= 0) b.append("\"\\/\b\f\n\r\t".charAt(k));
            else if (c == 'u' && i + 4 < s.length()) {
                try { b.append((char) Integer.parseInt(s.substring(i + 1, i + 5), 16)); } catch (NumberFormatException e) { throw error("bad \\u escape"); }
                i += 4;
            } else throw error("unknown escape");
        }
        throw error("this string is never closed");
    }

    static String quote(String v) {
        StringBuilder b = new StringBuilder("\"");
        for (int k = 0; k < v.length(); k++) {
            char c = v.charAt(k);
            switch (c) {
                case '"' -> b.append("\\\"");
                case '\\' -> b.append("\\\\");
                case '\n' -> b.append("\\n");
                case '\r' -> b.append("\\r");
                case '\t' -> b.append("\\t");
                default -> { if (c < ' ') b.append(String.format("\\u%04x", (int) c)); else b.append(c); }
            }
        }
        return b.append('"').toString();
    }

    /** Writes any value. indent "" gives the compact form. */
    static String write(Object v, String indent) { return write(v, indent, ""); }

    private static String write(Object v, String indent, String pad) {
        if (v instanceof String t) return quote(t);
        if (v instanceof Double d) return d == Math.rint(d) && Math.abs(d) < 1e15 ? String.valueOf(d.longValue()) : d.toString();
        boolean map = v instanceof Map<?, ?>;
        if (!map && !(v instanceof List<?>)) return String.valueOf(v);
        List<String> parts = new ArrayList<>();
        if (map) ((Map<?, ?>) v).forEach((k, x) -> parts.add(quote(String.valueOf(k)) + (indent.isEmpty() ? ":" : ": ") + write(x, indent, pad + indent)));
        else ((List<?>) v).forEach(x -> parts.add(write(x, indent, pad + indent)));
        String open = map ? "{" : "[", close = map ? "}" : "]";
        if (parts.isEmpty()) return open + close;
        if (indent.isEmpty()) return open + String.join(",", parts) + close;
        return open + "\n" + pad + indent + String.join(",\n" + pad + indent, parts) + "\n" + pad + close;
    }
}
