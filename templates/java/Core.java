package app;

@@if use.port_scan || use.dns_lookup || need.walk || need.notes || use.hash_file || use.http_request
import java.io.IOException;
@@end
@@if use.hash_file
import java.io.InputStream;
@@end
@@if use.port_scan || use.dns_lookup
import java.net.InetAddress;
@@end
@@if use.port_scan
import java.net.Inet4Address;
import java.net.InetSocketAddress;
import java.net.Socket;
@@end
@@if use.http_request
import java.net.URI;
import java.net.http.HttpClient;
import java.net.http.HttpRequest;
import java.net.http.HttpResponse;
import java.time.Duration;
@@end
@@if use.url_encode
import java.net.URLEncoder;
@@end
import java.nio.charset.StandardCharsets;
@@if need.walk || need.notes || use.hash_file
import java.nio.file.Files;
import java.nio.file.Path;
@@end
@@if use.note_add
import java.nio.file.StandardOpenOption;
@@end
@@if need.sha
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
@@end
@@if use.timestamp
import java.time.Instant;
import java.time.LocalDate;
import java.time.LocalDateTime;
import java.time.ZoneOffset;
import java.time.format.DateTimeFormatter;
import java.time.format.DateTimeParseException;
@@end
import java.util.ArrayList;
@@if need.b64
import java.util.Base64;
@@end
@@if use.csv_sort
import java.util.Comparator;
@@end
import java.util.HashMap;
@@if need.sha
import java.util.HexFormat;
@@end
@@if use.json_to_csv || use.csv_to_json || use.disk_usage
import java.util.LinkedHashMap;
@@end
@@if use.json_to_csv
import java.util.LinkedHashSet;
@@end
import java.util.List;
import java.util.Locale;
import java.util.Map;
@@if use.sort_lines || use.dns_lookup
import java.util.TreeSet;
@@end
@@if use.port_scan
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
@@end
@@if use.markdown_to_html
import java.util.regex.Matcher;
import java.util.regex.Pattern;
@@end
@@if need.walk
import java.util.stream.Stream;
@@end

/**
 * What @@{app.name|comment} can do.
 *
 * <p>Every ability is a plain function that takes text and returns text. {@link #COMMANDS}
 * describes them, so the interface can list, document and call them. To add your own: write
 * a function, then add an entry to COMMANDS.
 */
final class Core {
    record Param(String name, String label, String type, String fallback, String... choices) {}

    interface Ability { String run(Map<String, String> args) throws Exception; }

    record Command(String id, String name, String title, String help, Ability run, Param... params) {}

    /** An error with a message meant for people. */
    static final class Problem extends RuntimeException {
        Problem(String message) { super(message); }
    }

    static final int LIMIT = 2000; // most lines any search returns

    static final List<Command> COMMANDS = List.of(
@@for c in cmds
        new Command("@@{c.id}", "@@{c.name}", "@@{c.title|json}", "@@{c.help|json}", Core::@@{c.id|camel}@@{?c.params:,}@@{?!c.params:)}@@{?!c.params && !c.last:,}
@@for p in c.params
            new Param("@@{p.name}", "@@{p.label|json}", "@@{p.type}", "@@{p.default|json}", "@@{p.choice_list|json}".split(","))@@{?!p.last:,}@@{?p.last:)}@@{?p.last && !c.last:,}
@@end
@@end
    );

    private Core() {}

    /** Runs a command by id or name. Missing values fall back to their defaults. */
    static String run(String command, Map<String, String> args) throws Exception {
        for (Command c : COMMANDS) {
            if (!c.id().equals(command) && !c.name().equals(command)) continue;
            Map<String, String> values = new HashMap<>();
            for (Param p : c.params()) values.put(p.name(), args.getOrDefault(p.name(), p.fallback()));
            return c.run().run(values);
        }
        throw new Problem("Unknown command: " + command);
    }
@@if need.walk || use.hash_file

    private static Path home(String path) {
        return Path.of(path.equals("~") || path.startsWith("~/") ? System.getProperty("user.home") + path.substring(1) : path.isEmpty() ? "." : path);
    }
@@end
@@if need.walk

    /** Every regular file below a folder, skipping hidden folders and links. */
    private static List<Path> files(String folder) throws IOException {
        Path root = home(folder);
        if (!Files.isDirectory(root)) throw new Problem("Folder not found: " + root);
        List<Path> out = new ArrayList<>();
        collect(root, out);
        return out;
    }

    private static void collect(Path dir, List<Path> out) {
        List<Path> all;
        try (Stream<Path> s = Files.list(dir)) { all = s.sorted((a, b) -> a.getFileName().toString().compareTo(b.getFileName().toString())).toList(); } catch (IOException e) { return; }
        for (Path p : all) if (Files.isRegularFile(p, java.nio.file.LinkOption.NOFOLLOW_LINKS)) out.add(p);
        for (Path p : all) if (Files.isDirectory(p, java.nio.file.LinkOption.NOFOLLOW_LINKS) && !p.getFileName().toString().startsWith(".")) collect(p, out);
    }
@@end
@@if use.find_files || use.disk_usage

    private static String size(long n) {
        if (n < 1024) return n + " B";
        String[] units = {"KB", "MB", "GB", "TB"};
        double f = n;
        int i = -1;
        while (f >= 1024 && i < 3) { f /= 1024; i++; }
        return String.format(Locale.ROOT, "%.1f %s", f, units[i]);
    }
@@end
@@if use.search_text || use.replace_in_files

    /** File content byte for byte, or null for binary files and anything unreadable. */
    private static String readText(Path path) {
        try {
            byte[] data = Files.readAllBytes(path);
            for (int i = 0; i < Math.min(data.length, 4096); i++) if (data[i] == 0) return null;
            String text = new String(data, StandardCharsets.UTF_8);
            return text.getBytes(StandardCharsets.UTF_8).length == data.length ? text : null; // leave other encodings alone
        } catch (IOException e) { return null; }
    }

    private static int count(String text, String find) {
        int n = 0;
        for (int i = text.indexOf(find); i >= 0; i = text.indexOf(find, i + find.length())) n++;
        return n;
    }
@@end
@@if need.csv

    /** Rows of a table; the first one is the header. The separator is detected. */
    private static List<List<String>> table(String text) {
        String first = text.lines().findFirst().orElse("");
        char sep = ',';
        for (char c : new char[] {';', '\t'}) { char best = sep; if (first.chars().filter(x -> x == c).count() > first.chars().filter(x -> x == best).count()) sep = c; }
        List<List<String>> rows = new ArrayList<>();
        List<String> row = new ArrayList<>();
        StringBuilder cell = new StringBuilder();
        boolean quoted = false;
        for (int i = 0; i <= text.length(); i++) {
            char c = i < text.length() ? text.charAt(i) : '\n';
            if (quoted && i < text.length()) {
                if (c != '"') cell.append(c);
                else if (i + 1 < text.length() && text.charAt(i + 1) == '"') { cell.append('"'); i++; }
                else quoted = false;
            } else if (c == '"' && cell.isEmpty()) quoted = true;
            else if (c == sep) { row.add(cell.toString()); cell.setLength(0); }
            else if (c == '\n') {
                row.add(cell.toString());
                cell.setLength(0);
                if (row.size() > 1 || !row.get(0).isEmpty()) rows.add(row);
                row = new ArrayList<>();
            } else if (c != '\r') cell.append(c);
        }
        if (rows.isEmpty()) throw new Problem("Paste a table with a header row first.");
        for (List<String> r : rows) while (r.size() < rows.get(0).size()) r.add("");
        return rows;
    }

    private static Double number(String s) {
        try { return s.isBlank() || s.matches(".*[a-df-zA-DF-Z].*") ? null : Double.valueOf(s.strip()); } catch (NumberFormatException e) { return null; }
    }
@@end
@@if use.json_to_csv || use.csv_filter || use.csv_sort

    private static String writeCsv(List<List<String>> rows) {
        StringBuilder b = new StringBuilder();
        for (List<String> r : rows) {
            for (int i = 0; i < r.size(); i++) {
                String c = r.get(i);
                if (i > 0) b.append(',');
                b.append(c.matches("(?s).*[\",\r\n].*") ? '"' + c.replace("\"", "\"\"") + '"' : c);
            }
            b.append('\n');
        }
        return b.toString();
    }
@@end
@@if use.csv_filter || use.csv_sort

    private static int column(List<String> head, String name) {
        for (int i = 0; i < head.size(); i++) if (head.get(i).strip().equalsIgnoreCase(name.strip())) return i;
        throw new Problem("No column named '" + name + "'. Columns: " + String.join(", ", head));
    }
@@end
@@if need.sha

    private static MessageDigest sha256() {
        try { return MessageDigest.getInstance("SHA-256"); } catch (NoSuchAlgorithmException e) { throw new IllegalStateException(e); }
    }
@@end
@@if use.http_request

    private static String httpRequest(Map<String, String> a) throws Exception {
        String url = a.get("url").contains("://") ? a.get("url") : "https://" + a.get("url");
        String body = a.get("body"), method = a.get("method").toUpperCase(Locale.ROOT);
        if (!url.matches("(?i)https?://.*")) throw new Problem("Only http and https addresses are supported.");
        Map<String, String> headers = new java.util.TreeMap<>(String.CASE_INSENSITIVE_ORDER);
        headers.put("User-Agent", "@@{app.slug}/@@{app.version|json}");
        if (!body.isEmpty()) headers.put("Content-Type", body.startsWith("{") || body.startsWith("[") ? "application/json" : "text/plain");
        for (String line : a.get("headers").split("\n")) {
            int at = line.indexOf(':');
            if (at > 0) headers.put(line.substring(0, at).strip(), line.substring(at + 1).strip());
        }
        HttpRequest.Builder req = HttpRequest.newBuilder(URI.create(url)).timeout(Duration.ofSeconds(30))
            .method(method.isEmpty() ? "GET" : method, body.isEmpty() ? HttpRequest.BodyPublishers.noBody() : HttpRequest.BodyPublishers.ofString(body));
        headers.forEach(req::setHeader);
        HttpResponse<String> res;
        try {
            res = HttpClient.newBuilder().version(HttpClient.Version.HTTP_1_1).followRedirects(HttpClient.Redirect.NORMAL).connectTimeout(Duration.ofSeconds(15)).build().send(req.build(), HttpResponse.BodyHandlers.ofString());
        } catch (IOException e) {
            throw new Problem("Request failed: " + (e.getMessage() == null ? "no connection" : e.getMessage()));
        }
        StringBuilder head = new StringBuilder("HTTP " + res.statusCode() + "\n");
        res.headers().map().forEach((k, v) -> head.append(k).append(": ").append(String.join(", ", v)).append('\n'));
        return head + "\n" + res.body();
    }
@@end
@@if use.port_scan

    private static String portScan(Map<String, String> a) throws Exception {
        List<Integer> wanted = new ArrayList<>();
        for (String part : a.get("ports").replace(" ", "").split(",")) {
            if (part.isEmpty()) continue;
            if (!part.matches("\\d{1,6}(-\\d{1,6})?")) throw new Problem("Not a port: " + part);
            String[] range = part.split("-");
            for (int p = Integer.parseInt(range[0]); p <= Integer.parseInt(range[range.length - 1]) && wanted.size() < LIMIT; p++) if (p > 0 && p < 65536) wanted.add(p);
        }
        InetAddress address = null;
        try { for (InetAddress x : InetAddress.getAllByName(a.get("host").strip())) if (address == null || x instanceof Inet4Address && !(address instanceof Inet4Address)) address = x; } catch (IOException e) { throw new Problem("No address found for " + a.get("host")); }
        InetAddress target = address;
        ExecutorService pool = Executors.newFixedThreadPool(64);
        List<Future<Boolean>> answers = new ArrayList<>();
        for (int p : wanted) answers.add(pool.submit(() -> { try (Socket s = new Socket()) { s.connect(new InetSocketAddress(target, p), 600); return true; } catch (IOException e) { return false; } }));
        pool.shutdown();
        List<String> out = new ArrayList<>();
        for (int i = 0; i < wanted.size(); i++) if (answers.get(i).get()) out.add(wanted.get(i) + "\topen");
        out.add(out.size() + " of " + wanted.size() + " ports open on " + a.get("host") + " (" + target.getHostAddress() + ")");
        return String.join("\n", out);
    }
@@end
@@if use.dns_lookup

    private static String dnsLookup(Map<String, String> a) {
        TreeSet<String> found = new TreeSet<>();
        try { for (InetAddress x : InetAddress.getAllByName(a.get("host").strip())) found.add(x.getHostAddress()); } catch (IOException e) { throw new Problem("No address found for " + a.get("host")); }
        return String.join("\n", found);
    }
@@end
@@if use.find_files

    private static String findFiles(Map<String, String> a) throws IOException {
        List<String> hits = new ArrayList<>();
        for (Path p : files(a.get("dir"))) if (hits.size() < LIMIT && p.getFileName().toString().toLowerCase().contains(a.get("pattern").toLowerCase())) hits.add(p + "\t" + size(Files.size(p)));
        hits.add(hits.size() + " files");
        return String.join("\n", hits);
    }
@@end
@@if use.search_text

    private static String searchText(Map<String, String> a) throws IOException {
        String query = a.get("query");
        if (query.isEmpty()) throw new Problem("Enter the text to search for.");
        List<String> hits = new ArrayList<>();
        for (Path p : files(a.get("dir"))) {
            String text = readText(p);
            if (text == null || !text.contains(query)) continue;
            String[] lines = text.split("\n");
            for (int i = 0; i < lines.length && hits.size() < LIMIT; i++) if (lines[i].contains(query)) { String t = lines[i].strip(); hits.add(p + ":" + (i + 1) + ": " + t.substring(0, Math.min(200, t.length()))); }
        }
        hits.add(hits.size() + " matches");
        return String.join("\n", hits);
    }
@@end
@@if use.bulk_rename

    private static String bulkRename(Map<String, String> a) throws IOException {
        String find = a.get("find"), replace = a.get("replace");
        boolean apply = a.get("apply").equals("yes");
        if (find.isEmpty() || replace.contains("/")) throw new Problem("Enter the text to find. The new text cannot contain a slash.");
        List<String> lines = new ArrayList<>();
        int count = 0;
        for (Path p : files(a.get("dir"))) {
            String name = p.getFileName().toString();
            if (!name.contains(find)) continue;
            Path target = p.resolveSibling(name.replace(find, replace));
            if (Files.exists(target)) { lines.add("skipped, already exists: " + target); continue; }
            lines.add(p + " -> " + target.getFileName());
            count++;
            if (apply) Files.move(p, target);
        }
        lines.add(count + " files " + (apply ? "renamed" : "would be renamed. Turn on 'Apply changes' to do it."));
        return String.join("\n", lines);
    }
@@end
@@if use.replace_in_files

    private static String replaceInFiles(Map<String, String> a) throws IOException {
        String find = a.get("find");
        boolean apply = a.get("apply").equals("yes");
        if (find.isEmpty()) throw new Problem("Enter the text to find.");
        List<String> lines = new ArrayList<>();
        int total = 0;
        for (Path p : files(a.get("dir"))) {
            String text = readText(p);
            int n = text == null ? 0 : count(text, find);
            if (n == 0) continue;
            lines.add(p + ": " + n);
            total += n;
            if (apply) Files.writeString(p, text.replace(find, a.get("replace")));
        }
        lines.add(total + " matches " + (apply ? "replaced" : "would be replaced. Turn on 'Apply changes' to do it."));
        return String.join("\n", lines);
    }
@@end
@@if use.hash_file

    private static String hashFile(Map<String, String> a) throws IOException {
        MessageDigest md = sha256();
        if (!Files.isRegularFile(home(a.get("path")))) throw new Problem("File not found: " + a.get("path"));
        try (InputStream in = Files.newInputStream(home(a.get("path")))) { byte[] buf = new byte[65536]; for (int n; (n = in.read(buf)) > 0; ) md.update(buf, 0, n); }
        return HexFormat.of().formatHex(md.digest()) + "  " + a.get("path");
    }
@@end
@@if use.disk_usage

    private static String diskUsage(Map<String, String> a) throws IOException {
        Path root = home(a.get("dir"));
        Map<String, Long> sizes = new LinkedHashMap<>();
        long total = 0;
        for (Path p : files(a.get("dir"))) {
            Path rel = root.relativize(p);
            long n = Files.size(p);
            sizes.merge(rel.getName(0) + (rel.getNameCount() > 1 ? "/" : ""), n, Long::sum);
            total += n;
        }
        StringBuilder b = new StringBuilder();
        sizes.entrySet().stream().sorted((x, y) -> Long.compare(y.getValue(), x.getValue())).forEach(e -> b.append(String.format("%10s  %s%n", size(e.getValue()), e.getKey())));
        return b + String.format("%10s  total", size(total));
    }
@@end
@@if use.json_format

    private static String jsonFormat(Map<String, String> a) { return Json.write(Json.parse(a.get("text")), "  "); }
@@end
@@if use.markdown_to_html

    private static final Pattern HEADING = Pattern.compile("^(#{1,6})\\s+(.*)"), ITEM = Pattern.compile("^\\s*[-*]\\s+(.*)");

    private static String escape(String s) { return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace("\"", "&quot;").replace("'", "&#x27;"); }

    private static String inline(String s) {
        return escape(s).replaceAll("`([^`]+)`", "<code>$1</code>").replaceAll("\\*\\*([^*]+)\\*\\*", "<strong>$1</strong>").replaceAll("\\*([^*]+)\\*", "<em>$1</em>")
            .replaceAll("\\[([^\\]]+)\\]\\(((?:https?:|/|#|mailto:)[^)\\s]*)\\)", "<a href=\"$2\">$1</a>");
    }

    private static String markdownToHtml(Map<String, String> a) {
        List<String> out = new ArrayList<>(), para = new ArrayList<>();
        boolean inList = false, inCode = false;
        for (String line : (a.get("text").replaceAll("\n$", "") + "\n").split("\n", -1)) {
            Matcher h = HEADING.matcher(line), item = ITEM.matcher(line);
            boolean fence = line.startsWith("```"), isItem = !inCode && item.matches(), text = !inCode && !fence && !isItem && !line.isBlank() && !h.matches();
            if (inCode && !fence) { out.add(escape(line)); continue; }
            if (text) { para.add(line.strip()); continue; }
            if (!para.isEmpty()) { out.add("<p>" + inline(String.join(" ", para)) + "</p>"); para.clear(); } // anything else ends the paragraph
            if (inList && !isItem) { out.add("</ul>"); inList = false; }
            if (fence) { out.add(inCode ? "</code></pre>" : "<pre><code>"); inCode = !inCode; }
            else if (isItem) { if (!inList) out.add("<ul>"); inList = true; out.add("<li>" + inline(item.group(1)) + "</li>"); }
            else if (h.matches()) out.add("<h" + h.group(1).length() + ">" + inline(h.group(2)) + "</h" + h.group(1).length() + ">");
        }
        return String.join("\n", out);
    }
@@end
@@if use.text_stats

    private static String textStats(Map<String, String> a) {
        String t = a.get("text");
        int words = t.isBlank() ? 0 : t.strip().split("\\s+").length;
        return "Lines\t" + t.lines().count() + "\nWords\t" + words + "\nCharacters\t" + t.codePointCount(0, t.length()) + "\nBytes\t" + t.getBytes(StandardCharsets.UTF_8).length + "\nReading time\t" + Math.max(1, Math.round(words / 220.0)) + " min";
    }
@@end
@@if use.sort_lines

    private static String sortLines(Map<String, String> a) {
        List<String> lines = a.get("text").lines().toList();
        return String.join("\n", a.get("unique").equals("yes") ? new TreeSet<>(lines) : lines.stream().sorted().toList());
    }
@@end
@@if use.json_to_yaml

    private static String scalar(Object v) {
        if (v instanceof String s && s.matches("[A-Za-z_][A-Za-z0-9_ ./@-]*") && s.strip().equals(s) && !s.matches("(?i)true|false|null|yes|no|on|off")) return s;
        return Json.write(v, "");
    }

    private static boolean nested(Object v) { return v instanceof Map<?, ?> m && !m.isEmpty() || v instanceof List<?> l && !l.isEmpty(); }

    private static List<String> yaml(Object v, String pad) {
        List<String> out = new ArrayList<>();
        if (v instanceof Map<?, ?> m) m.forEach((k, x) -> {
            if (nested(x)) { out.add(pad + scalar(k) + ":"); out.addAll(yaml(x, pad + "  ")); } else out.add(pad + scalar(k) + ": " + scalar(x));
        });
        else for (Object x : (List<?>) v) {
            if (!nested(x)) { out.add(pad + "- " + scalar(x)); continue; }
            List<String> inner = yaml(x, pad + "  ");
            inner.set(0, pad + "- " + inner.get(0).stripLeading()); // first member next to the dash
            out.addAll(inner);
        }
        return out;
    }

    private static String jsonToYaml(Map<String, String> a) {
        Object v = Json.parse(a.get("text"));
        return nested(v) ? String.join("\n", yaml(v, "")) : scalar(v);
    }
@@end
@@if use.csv_to_json

    private static String csvToJson(Map<String, String> a) {
        List<List<String>> rows = table(a.get("text"));
        List<Object> out = new ArrayList<>();
        for (List<String> r : rows.subList(1, rows.size())) {
            Map<String, Object> o = new LinkedHashMap<>();
            for (int i = 0; i < rows.get(0).size(); i++) o.put(rows.get(0).get(i), r.get(i).matches("-?(0|[1-9]\\d*)(\\.\\d+)?([eE][+-]?\\d+)?") ? new Json.Num(r.get(i)) : r.get(i));
            out.add(o);
        }
        return Json.write(out, "  ");
    }
@@end
@@if use.json_to_csv

    private static String jsonToCsv(Map<String, String> a) {
        if (!(Json.parse(a.get("text")) instanceof List<?> list) || !list.stream().allMatch(x -> x instanceof Map<?, ?>)) throw new Problem("Expected an array of objects, like [{\"name\": \"Ada\"}].");
        LinkedHashSet<String> head = new LinkedHashSet<>();
        for (Object x : list) for (Object k : ((Map<?, ?>) x).keySet()) head.add((String) k);
        List<List<String>> rows = new ArrayList<>(List.of(new ArrayList<>(head)));
        for (Object x : list) {
            List<String> r = new ArrayList<>();
            for (String k : head) { Object v = ((Map<?, ?>) x).get(k); r.add(v == null ? "" : v instanceof String s ? s : Json.write(v, "")); }
            rows.add(r);
        }
        return writeCsv(rows);
    }
@@end
@@if use.base64_encode

    private static String base64Encode(Map<String, String> a) { return Base64.getEncoder().encodeToString(a.get("text").getBytes(StandardCharsets.UTF_8)); }
@@end
@@if use.base64_decode

    private static String base64Decode(Map<String, String> a) {
        try { return new String(Base64.getDecoder().decode(a.get("text").replaceAll("\\s+", "")), StandardCharsets.UTF_8); } catch (IllegalArgumentException e) { throw new Problem("This is not valid Base64."); }
    }
@@end
@@if use.url_encode

    private static String urlEncode(Map<String, String> a) { return URLEncoder.encode(a.get("text"), StandardCharsets.UTF_8).replace("+", "%20").replace("*", "%2A").replace("%7E", "~"); }
@@end
@@if use.hash_text

    private static String hashText(Map<String, String> a) { return HexFormat.of().formatHex(sha256().digest(a.get("text").getBytes(StandardCharsets.UTF_8))); }
@@end
@@if use.timestamp

    private static String timestamp(Map<String, String> a) {
        String v = a.get("value").strip();
        if (v.matches("-?\\d{1,15}")) return DateTimeFormatter.ofPattern("yyyy-MM-dd HH:mm:ss 'UTC'").withZone(ZoneOffset.UTC).format(Instant.ofEpochSecond(Long.parseLong(v)));
        v = v.replace(" UTC", "").replace(' ', 'T');
        try { return String.valueOf((v.length() > 10 ? LocalDateTime.parse(v) : LocalDate.parse(v).atStartOfDay()).toEpochSecond(ZoneOffset.UTC)); } catch (DateTimeParseException e) { throw new Problem("Use Unix seconds or YYYY-MM-DD HH:MM:SS."); }
    }
@@end
@@if use.csv_stats

    private static String plain(double d) { return new java.math.BigDecimal(d).round(new java.math.MathContext(15)).stripTrailingZeros().toPlainString(); }

    private static String csvStats(Map<String, String> a) {
        List<List<String>> rows = table(a.get("text"));
        List<String> out = new ArrayList<>(List.of("column\tfilled\tempty\tmin\tmax\tmean"));
        for (int c = 0; c < rows.get(0).size(); c++) {
            int col = c;
            List<String> cells = rows.stream().skip(1).map(r -> r.get(col)).filter(x -> !x.isEmpty()).sorted().toList();
            List<Double> numbers = cells.stream().map(Core::number).filter(java.util.Objects::nonNull).sorted().toList();
            String low = cells.isEmpty() ? "" : cells.get(0), high = cells.isEmpty() ? "" : cells.get(cells.size() - 1), mean = "-";
            if (!cells.isEmpty() && numbers.size() == cells.size()) {
                low = plain(numbers.get(0));
                high = plain(numbers.get(numbers.size() - 1));
                mean = new java.math.BigDecimal(numbers.stream().mapToDouble(Double::doubleValue).average().orElse(0)).round(new java.math.MathContext(4)).stripTrailingZeros().toPlainString();
            }
            out.add(String.join("\t", rows.get(0).get(c), "" + cells.size(), "" + (rows.size() - 1 - cells.size()), low, high, mean));
        }
        out.add(rows.size() - 1 + " rows");
        return String.join("\n", out);
    }
@@end
@@if use.csv_filter

    private static String csvFilter(Map<String, String> a) {
        List<List<String>> rows = table(a.get("text")), out = new ArrayList<>(List.of(rows.get(0)));
        int i = column(rows.get(0), a.get("column"));
        for (List<String> r : rows.subList(1, rows.size())) if (r.get(i).toLowerCase().contains(a.get("contains").toLowerCase())) out.add(r);
        return writeCsv(out);
    }
@@end
@@if use.csv_sort

    private static String csvSort(Map<String, String> a) {
        List<List<String>> rows = table(a.get("text"));
        int i = column(rows.get(0), a.get("column"));
        // Numbers first, in numeric order, then text.
        Comparator<List<String>> order = (x, y) -> {
            Double m = number(x.get(i)), n = number(y.get(i));
            return m != null && n != null ? m.compareTo(n) : m != null ? -1 : n != null ? 1 : x.get(i).compareToIgnoreCase(y.get(i));
        };
        rows.subList(1, rows.size()).sort(a.get("order").equals("desc") ? order.reversed() : order);
        return writeCsv(rows);
    }
@@end
@@if use.system_info

    private static String systemInfo(Map<String, String> a) {
        String host = System.getenv().getOrDefault("HOSTNAME", System.getenv().getOrDefault("COMPUTERNAME", ""));
        if (host.isEmpty()) try { host = java.net.InetAddress.getLocalHost().getHostName(); } catch (java.io.IOException e) { host = "unknown"; }
        return "System\t" + System.getProperty("os.name") + " " + System.getProperty("os.version") + "\nMachine\t" + System.getProperty("os.arch") + "\nProcessors\t" + Runtime.getRuntime().availableProcessors() + "\nHost\t" + host + "\nRuntime\tJava " + Runtime.version() + "\nFolder\t" + System.getProperty("user.dir");
    }
@@end
@@if need.notes

    private static final Path NOTES = Path.of(System.getenv().getOrDefault("HOME", System.getProperty("user.home")), ".@@{app.slug}-notes.txt");

    private static List<String> notes() throws IOException { return Files.exists(NOTES) ? new ArrayList<>(Files.readAllLines(NOTES)) : new ArrayList<>(); }
@@end
@@if use.note_add

    private static String noteAdd(Map<String, String> a) throws IOException {
        if (a.get("text").isBlank()) throw new Problem("The note is empty.");
        Files.writeString(NOTES, a.get("text").strip().replaceAll("\\s+", " ") + "\n", StandardOpenOption.CREATE, StandardOpenOption.APPEND);
        return "Saved as note " + notes().size() + ".";
    }
@@end
@@if use.note_list

    private static String noteList(Map<String, String> a) throws IOException {
        List<String> all = notes(), out = new ArrayList<>();
        for (int i = 0; i < all.size(); i++) out.add(i + 1 + "\t" + all.get(i));
        return out.isEmpty() ? "No notes yet." : String.join("\n", out);
    }
@@end
@@if use.note_remove

    private static String noteRemove(Map<String, String> a) throws IOException {
        List<String> all = notes();
        int i = a.get("number").matches("\\d{1,8}") ? Integer.parseInt(a.get("number")) : 0;
        if (i < 1 || i > all.size()) throw new Problem("There is no note " + a.get("number") + ".");
        String gone = all.remove(i - 1);
        Files.write(NOTES, all);
        return "Removed: " + gone;
    }
@@end
@@for c in cmds
@@if c.custom

    /** @@{c.help|comment} */
    private static String @@{c.id|camel}(Map<String, String> a) {
        // Your code goes here. As a start it fills the text below with the values entered.
        String out = "@@{c.template|json}";
@@for p in c.params
        out = out.replace("{@@{p.name}}", a.get("@@{p.name}"));
@@end
        return out;
    }
@@end
@@end
}
