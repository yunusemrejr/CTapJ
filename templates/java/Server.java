package app;

import com.sun.net.httpserver.HttpExchange;
import com.sun.net.httpserver.HttpServer;
import java.io.IOException;
import java.net.InetSocketAddress;
import java.net.URLDecoder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
@@if auth
import java.security.MessageDigest;
@@end
@@if auth || data
import java.security.SecureRandom;
import java.time.Instant;
@@end
@@if auth
import java.util.ArrayList;
@@end
import java.util.HashMap;
@@if auth || data
import java.util.HexFormat;
@@end
import java.util.LinkedHashMap;
@@if auth
import java.util.List;
@@end
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.Executors;
@@if auth
import javax.crypto.Mac;
import javax.crypto.SecretKeyFactory;
import javax.crypto.spec.PBEKeySpec;
import javax.crypto.spec.SecretKeySpec;
@@end

/**
 * HTTP server: static files from public/ and a JSON API under /api/.
 *
 * <pre>
 * GET    /api/health                      is the server up?
@@if auth
 * GET    /api/me                          the signed-in user
 * POST   /api/signup, /api/login, /api/logout
@@end
@@if data
 * GET    /api/c/{collection}              list: ?q= &amp;page= &amp;size= &amp;parent=
 * POST   /api/c/{collection}              create
 * GET    /api/c/{collection}/{id}         read   (PUT changes, DELETE deletes)
@@end
@@if tools
 * POST   /api/tools/{ability}             run a function from Core
@@end
 * </pre>
 */
final class Server {
    private static final Path PUBLIC = Config.ROOT.resolve("public").toAbsolutePath().normalize();
    private static final Map<String, String> TYPES = Map.ofEntries(Map.entry("html", "text/html; charset=utf-8"), Map.entry("css", "text/css; charset=utf-8"), Map.entry("js", "text/javascript; charset=utf-8"), Map.entry("json", "application/json"), Map.entry("webmanifest", "application/manifest+json"), Map.entry("png", "image/png"), Map.entry("jpg", "image/jpeg"), Map.entry("jpeg", "image/jpeg"), Map.entry("svg", "image/svg+xml"), Map.entry("bmp", "image/bmp"), Map.entry("ico", "image/x-icon"), Map.entry("txt", "text/plain; charset=utf-8"));
@@if data
    private static Store store;
@@end
@@if auth || data
    private static final SecureRandom RANDOM = new SecureRandom();
@@end

    private Server() {}

    /** An error the visitor should see, with its HTTP status. */
    static final class Problem extends RuntimeException {
        final int status;
        Problem(int status, String message) { super(message); this.status = status; }
    }
@@if auth || data

    private static String randomHex(int bytes) {
        byte[] b = new byte[bytes];
        RANDOM.nextBytes(b);
        return HexFormat.of().formatHex(b);
    }

    private static String text(Object v) { return v == null ? "" : v.toString(); }
    private static long now() { return Instant.now().getEpochSecond(); }
@@end
@@if auth

    // ---- accounts ------------------------------------------------------------------------------
    private static final int WEEK = 7 * 24 * 3600;
    private static final Map<String, List<Long>> ATTEMPTS = new HashMap<>();
    private static byte[] secret;

    /** Signs session cookies. Created on first start and kept in data/secret.key. */
    private static byte[] loadSecret() throws IOException {
        Path file = Config.DATA.resolve("secret.key");
        if (!Files.exists(file)) {
            Files.createDirectories(Config.DATA);
            Files.writeString(file, randomHex(32));
            file.toFile().setReadable(false, false);
            file.toFile().setReadable(true, true);
        }
        return Files.readString(file).strip().getBytes(StandardCharsets.UTF_8);
    }

    private static boolean same(String a, String b) { return MessageDigest.isEqual(a.getBytes(StandardCharsets.UTF_8), b.getBytes(StandardCharsets.UTF_8)); }

    private static String sign(String body) throws Exception {
        Mac mac = Mac.getInstance("HmacSHA256");
        mac.init(new SecretKeySpec(secret, "HmacSHA256"));
        return HexFormat.of().formatHex(mac.doFinal(body.getBytes(StandardCharsets.UTF_8)));
    }

    private static String hashPassword(String password, String salt) throws Exception {
        byte[] key = SecretKeyFactory.getInstance("PBKDF2WithHmacSHA256").generateSecret(new PBEKeySpec(password.toCharArray(), HexFormat.of().parseHex(salt), 600_000, 256)).getEncoded();
        return salt + "$" + HexFormat.of().formatHex(key);
    }

    private static Map<String, Object> first(Store.Page page) { return page.items().isEmpty() ? null : page.items().get(0); }

    private static String makeToken(String id) throws Exception {
        String body = id + "." + (now() + WEEK);
        return body + "." + sign(body);
    }

    private static Map<String, Object> readToken(HttpExchange x) throws Exception {
        String cookies = x.getRequestHeaders().getFirst("Cookie");
        for (String c : cookies == null ? new String[0] : cookies.split(";\\s*")) {
            String[] parts = c.startsWith("sid=") ? c.substring(4).split("\\.") : new String[0];
            if (parts.length == 3 && same(sign(parts[0] + "." + parts[1]), parts[2]) && Long.parseLong(parts[1]) > now()) return first(store.find("users", Map.of("id", parts[0]), "", 1, 0));
        }
        return null;
    }

    private static Map<String, Object> publicUser(Map<String, Object> u) {
        if (u == null) return null;
        Map<String, Object> out = new LinkedHashMap<>();
        for (String k : List.of("id", "name", "email", "role")) out.put(k, u.get(k));
        return out;
    }

    private static Map<String, Object> signup(Map<String, Object> v) throws Exception {
        String name = text(v.get("name")).strip(), email = text(v.get("email")).strip().toLowerCase(Locale.ROOT), password = text(v.get("password"));
        if (name.isEmpty() || name.length() > 80 || email.length() > 200 || !email.contains("@")) throw new Problem(400, "Enter your name and a valid email address.");
        if (password.length() < 8) throw new Problem(400, "Use a password with at least 8 characters.");
        String hash = hashPassword(password, randomHex(16));
        synchronized (ATTEMPTS) {
            if (first(store.find("users", Map.of("email", email), "", 1, 0)) != null) throw new Problem(409, "This email address is already registered.");
            Map<String, Object> user = new LinkedHashMap<>();
            user.put("id", randomHex(12));
            user.put("name", name);
            user.put("email", email);
            user.put("password", hash);
            user.put("role", store.find("users", Map.of(), "", 1, 0).total() == 0 ? "admin" : "user"); // the first account runs the site
            user.put("created_at", now());
            store.insert("users", user);
            return user;
        }
    }

    private static Map<String, Object> login(Map<String, Object> v, String address) throws Exception {
        synchronized (ATTEMPTS) {
            List<Long> recent = ATTEMPTS.computeIfAbsent(address, k -> new ArrayList<>());
            recent.removeIf(t -> t < now() - 900);
            if (recent.size() >= 10) throw new Problem(429, "Too many attempts. Try again in a few minutes.");
        }
        Map<String, Object> user = first(store.find("users", Map.of("email", text(v.get("email")).strip().toLowerCase(Locale.ROOT)), "", 1, 0));
        String stored = user == null ? "00$00" : text(user.get("password")); // unknown accounts take just as long to answer
        if (!same(hashPassword(text(v.get("password")), stored.split("\\$")[0]), stored)) {
            synchronized (ATTEMPTS) { ATTEMPTS.get(address).add(now()); }
            throw new Problem(401, "Email or password is not correct.");
        }
        return user;
    }

    private static void cookie(HttpExchange x, String value, int age) {
        x.getResponseHeaders().set("Set-Cookie", "sid=" + value + "; Max-Age=" + age + "; Path=/; HttpOnly; SameSite=Lax" + (Config.get("cookie_secure", "").equals("true") ? "; Secure" : ""));
    }
@@end
@@if data

    // ---- records -----------------------------------------------------------------------------------
    private static boolean admin(Map<String, Object> user) { return user != null && "admin".equals(user.get("role")); }

    private static boolean allowed(String rule, Map<String, Object> user, Map<String, Object> record) {
        if (rule.equals("public") || admin(user)) return true;
        if (rule.equals("owner")) return user != null && (record == null || user.get("id").equals(record.get("user_id")));
        return rule.equals("user") && user != null;
    }

    /** Returns a record the user may read; a child is only as visible as its parent. */
    private static Map<String, Object> fetch(Store.Collection c, String id, Map<String, Object> user) throws Exception {
        Store.Page page = store.find(c.name(), Map.of("id", id), "", 1, 0);
        Map<String, Object> record = page.items().isEmpty() ? null : page.items().get(0);
        if (record == null || !allowed(c.read(), user, record)) throw new Problem(404, "This record does not exist or is private.");
        if (!c.parent().isEmpty() && !text(record.get("parent_id")).isEmpty()) fetch(Store.collection(c.parent()), text(record.get("parent_id")), user);
        return record;
    }

    /** Keeps known fields only, checks required ones and converts types. */
    private static Map<String, Object> clean(Store.Collection c, Map<String, Object> v) {
        Map<String, Object> out = new LinkedHashMap<>();
        for (Store.Field f : c.fields()) {
            String value = text(v.get(f.name())), label = f.name().replace('_', ' ');
            if (f.type().equals("bool")) { out.put(f.name(), value.matches("true|yes|1")); continue; }
            if (value.isBlank()) {
                if (f.required()) throw new Problem(400, "Fill in: " + label + ".");
                out.put(f.name(), f.type().equals("number") ? null : "");
            } else if (f.type().equals("number")) {
                try { out.put(f.name(), Double.valueOf(value)); } catch (NumberFormatException e) { throw new Problem(400, "This must be a number: " + label + "."); }
            } else {
                if (f.type().equals("email") && !value.contains("@")) throw new Problem(400, "Enter a valid email address.");
                out.put(f.name(), value.substring(0, Math.min(value.length(), f.type().equals("long") ? 100_000 : 500)));
            }
        }
        return out;
    }

    private static int number(String s, int fallback) { return s != null && s.matches("\\d{1,8}") ? Integer.parseInt(s) : fallback; }

    private static Object records(String method, String name, String id, Map<String, String> query, Map<String, Object> v, Map<String, Object> user) throws Exception {
        Store.Collection c = Store.collection(name);
        if (c == null) throw new Problem(404, "Unknown collection.");
        Store.Collection up = c.parent().isEmpty() ? null : Store.collection(c.parent());
        int denied = user == null ? 401 : 403;
        if (id.isEmpty() && method.equals("GET")) {
            Map<String, Object> where = new LinkedHashMap<>();
            String parent = query.getOrDefault("parent", "");
            if (!allowed(c.read(), user, null)) throw new Problem(denied, "Log in with an account that may see this.");
            if (c.read().equals("owner") && !admin(user)) where.put("user_id", user.get("id"));
            if (!parent.isEmpty()) {
                where.put("parent_id", parent);
                if (up != null) fetch(up, parent, user);
            } else if (up != null && !up.read().equals("public") && !admin(user)) throw new Problem(400, "Name the parent record.");
            int size = Math.min(100, Math.max(1, number(query.get("size"), 20))), page = Math.max(1, number(query.get("page"), 1));
            Store.Page found = store.find(c.name(), where, query.getOrDefault("q", ""), size, (page - 1) * size);
            Map<String, Object> out = new LinkedHashMap<>();
            out.put("items", found.items());
            out.put("total", found.total());
            out.put("page", page);
            out.put("size", size);
            return out;
        }
        if (id.isEmpty() && method.equals("POST")) {
            if (!allowed(c.create(), user, null)) throw new Problem(denied, "Log in with an account that may add this.");
            String parent = up == null ? "" : text(v.get("parent_id"));
            if (up != null) fetch(up, parent, user);
            Map<String, Object> record = new LinkedHashMap<>();
            record.put("id", randomHex(12));
            record.put("parent_id", parent);
            record.put("user_id", user == null ? "" : user.get("id"));
            record.put("author", user == null ? "" : user.get("name"));
            record.put("created_at", now());
            record.putAll(clean(c, v));
            store.insert(c.name(), record);
            return record;
        }
        Map<String, Object> record = fetch(c, id, user);
        if (method.equals("GET")) return record;
@@if auth
        if (!admin(user) && (user == null || text(record.get("user_id")).isEmpty() || !record.get("user_id").equals(user.get("id")))) throw new Problem(denied, "Only the author or an administrator can change this.");
@@elif !local
        if (!method.equals("GET")) throw new Problem(403, "Records cannot be changed here: this site has no accounts.");
@@end
        if (method.equals("PUT")) {
            Map<String, Object> merged = new LinkedHashMap<>(record);
            merged.putAll(v);
            Map<String, Object> values = clean(c, merged);
            store.update(c.name(), id, values);
            record.putAll(values);
            return record;
        }
        if (method.equals("DELETE")) { store.delete(c.name(), id); return Map.of("ok", true); }
        throw new Problem(405, "Method not allowed.");
    }
@@end

    // ---- HTTP ------------------------------------------------------------------------------------------
    private static void send(HttpExchange x, int status, byte[] body, String type, String cache) throws IOException {
        var h = x.getResponseHeaders();
        h.set("Content-Type", type);
        h.set("Cache-Control", cache);
        h.set("X-Content-Type-Options", "nosniff");
        h.set("Referrer-Policy", "same-origin");
        h.set("X-Frame-Options", "SAMEORIGIN");
        h.set("Content-Security-Policy", "default-src 'self'; img-src 'self' data: https:; style-src 'self' 'unsafe-inline' https://fonts.googleapis.com; font-src 'self' https://fonts.gstatic.com");
        boolean head = x.getRequestMethod().equals("HEAD");
        x.sendResponseHeaders(status, head || body.length == 0 ? -1 : body.length);
        if (!head && body.length > 0) x.getResponseBody().write(body);
    }

    private static void json(HttpExchange x, int status, Object data) throws IOException {
        send(x, status, Json.write(data, "").getBytes(StandardCharsets.UTF_8), "application/json; charset=utf-8", "no-store");
    }

    private static void staticFile(HttpExchange x, String path) throws IOException {
        String name = path.endsWith("/") ? path + "index.html" : path.substring(path.lastIndexOf('/')).contains(".") ? path : path + ".html";
        Path file = PUBLIC.resolve(name.substring(1)).normalize();
        int status = 200;
        if (!file.startsWith(PUBLIC) || !Files.isRegularFile(file)) { status = 404; file = PUBLIC.resolve("404.html"); }
        String full = file.getFileName().toString(), ext = full.substring(full.lastIndexOf('.') + 1).toLowerCase(Locale.ROOT);
        send(x, status, Files.readAllBytes(file), TYPES.getOrDefault(ext, "application/octet-stream"), "no-cache");
    }

    private static String decode(String s) {
        try { return URLDecoder.decode(s, StandardCharsets.UTF_8); } catch (IllegalArgumentException e) { throw new Problem(400, "Bad address."); }
    }

    @SuppressWarnings("unchecked")
    private static Map<String, Object> readBody(HttpExchange x) throws IOException {
        // Browsers cannot send this type across sites without asking first: it stops CSRF.
        String type = x.getRequestHeaders().getFirst("Content-Type");
        byte[] raw = x.getRequestBody().readNBytes(2_000_001);
        if (type == null || !type.startsWith("application/json")) throw new Problem(415, "Send JSON.");
        if (raw.length > 2_000_000) throw new Problem(413, "This is too large.");
        if (raw.length == 0) return new HashMap<>();
        try { if (Json.parse(new String(raw, StandardCharsets.UTF_8)) instanceof Map<?, ?> m) return (Map<String, Object>) m; } catch (IllegalArgumentException e) { throw new Problem(400, "The JSON is not valid."); }
        throw new Problem(400, "Expected a JSON object.");
    }

    private static void api(HttpExchange x, String path) throws Exception {
        String[] parts = (path.substring(5) + "/ / / ").split("/");
        String area = parts[0], name = parts[1].strip(), id = parts[2].strip(), method = x.getRequestMethod().equals("HEAD") ? "GET" : x.getRequestMethod();
        Map<String, Object> body = method.equals("GET") ? Map.of() : readBody(x);
@@if data
        Map<String, String> query = new HashMap<>();
        String raw = x.getRequestURI().getRawQuery();
        for (String pair : raw == null ? new String[0] : raw.split("&")) { int eq = pair.indexOf('='); if (eq > 0) query.put(decode(pair.substring(0, eq)), decode(pair.substring(eq + 1))); }
@@end
@@if auth
        Map<String, Object> user = readToken(x);
@@elif data
        Map<String, Object> user = null;
@@end
        boolean post = method.equals("POST");
        if (area.equals("health")) { Map<String, Object> out = new LinkedHashMap<>(); out.put("ok", true); out.put("name", Main.NAME); out.put("version", Main.VERSION); json(x, 200, out); }
@@if auth
        else if (area.equals("me")) { Map<String, Object> out = new HashMap<>(); out.put("user", publicUser(user)); json(x, 200, out); }
        else if (post && (area.equals("signup") || area.equals("login"))) {
            Map<String, Object> u = area.equals("signup") ? signup(body) : login(body, x.getRemoteAddress().getAddress().getHostAddress());
            cookie(x, makeToken(text(u.get("id"))), WEEK);
            json(x, 200, Map.of("user", publicUser(u)));
        } else if (post && area.equals("logout")) { cookie(x, "", 0); json(x, 200, Map.of("ok", true)); }
@@end
@@if data
        else if (area.equals("c")) json(x, post ? 201 : 200, records(method, name, id, query, body, user));
@@end
@@if tools
        else if (post && area.equals("tools")) {
            Map<String, String> args = new HashMap<>();
            body.forEach((k, v) -> args.put(k, String.valueOf(v)));
            String out;
            try { out = Core.run(name, args); } catch (Core.Problem | IllegalArgumentException | IOException e) { throw new Problem(400, String.valueOf(e.getMessage())); }
            json(x, 200, Map.of("output", out));
        }
@@end
        else throw new Problem(404, "Not found.");
    }

    private static void handle(HttpExchange x) {
        try (x) {
            try {
@@if local
                // Only this computer may talk to the app, whatever name it was reached by.
                String host = x.getRequestHeaders().getFirst("Host");
                if (host == null || !host.matches("(127\\.0\\.0\\.1|localhost)(:\\d+)?")) throw new Problem(403, "This app only answers on this computer.");
@@end
                String path = decode(x.getRequestURI().getRawPath().replace("+", "%2B"));
                if (!path.startsWith("/") || path.indexOf('\0') >= 0 || path.contains("..") || path.contains("\\")) throw new Problem(400, "Bad address.");
                if (path.startsWith("/api/")) api(x, path);
                else if (x.getRequestMethod().matches("GET|HEAD")) staticFile(x, path);
                else throw new Problem(405, "Method not allowed.");
            } catch (Problem p) {
                json(x, p.status, Map.of("error", p.getMessage()));
            } catch (Exception e) {
                System.err.println("error: " + x.getRequestMethod() + " " + x.getRequestURI() + ": " + e);
                json(x, 500, Map.of("error", "Something went wrong on the server."));
            }
            if (Config.get("log", "").equals("true")) System.out.println(x.getRequestMethod() + " " + x.getRequestURI());
        } catch (IOException e) { /* the visitor closed the connection */ }
    }

    static void start() throws Exception {
        String host = Config.get("host", "127.0.0.1");
        int port = Integer.parseInt(Config.get("port", "@@{port}"));
@@if data
        store = new Store();
@@end
@@if auth
        secret = loadSecret();
@@end
        HttpServer server;
        try { server = HttpServer.create(new InetSocketAddress(host, port), 64); } catch (IOException e) {
            System.err.println("Cannot use port " + port + ": " + e.getMessage() + ". Change it in @@{cfg.file}.");
            System.exit(1);
            return;
        }
        server.createContext("/", Server::handle);
        server.setExecutor(Executors.newCachedThreadPool());
        server.start();
        String url = "http://" + (host.equals("0.0.0.0") ? "127.0.0.1" : host) + ":" + port;
        System.out.println(Main.NAME + " is running at " + url + "  (stop with Ctrl+C)");
@@if local
        if (Config.get("open_window", "true").equals("true")) {
            String os = System.getProperty("os.name").toLowerCase(Locale.ROOT);
            try { new ProcessBuilder(os.contains("mac") ? new String[] {"open", url} : os.contains("win") ? new String[] {"rundll32", "url.dll,FileProtocolHandler", url} : new String[] {"xdg-open", url}).start(); } catch (IOException e) { /* no browser: the address is printed above */ }
        }
@@end
    }
}
