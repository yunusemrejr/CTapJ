package app;

@@if db.file
import java.io.IOException;
@@end
@@if !db.server
import java.nio.file.Files;
@@end
@@if db.file
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
@@end
@@if db.sql
import java.sql.Connection;
import java.sql.DriverManager;
import java.sql.PreparedStatement;
import java.sql.ResultSet;
import java.sql.SQLException;
@@end
import java.util.ArrayList;
@@if db.file
import java.util.HashMap;
@@end
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
@@if db.file
import java.util.Objects;
@@end

/**
 * Storage. The rest of the app only calls find, insert, update and delete.
@@if db.file
 * Records live in one JSON file per collection inside data/. Writes are atomic.
@@else
 * SQL is built from the SCHEMA table below; values always travel as parameters.
@@end
 */
final class Store {
    record Field(String name, String type, boolean required) {}

    /** One kind of record and who may do what with it. */
    record Collection(String name, String read, String create, String parent, Field... fields) {}

    record Page(List<Map<String, Object>> items, long total) {}

    static final List<Collection> SCHEMA = List.of(
@@for c in collections
        new Collection("@@{c.name}", "@@{c.read}", "@@{c.create}", "@@{c.parent}"@@{?c.fields:,}@@{?!c.fields:)}@@{?!c.fields && !c.last:,}
@@for f in c.fields
            new Field("@@{f.name}", "@@{f.type}", @@{?f.required:true}@@{?!f.required:false})@@{?!f.last:,}@@{?f.last:)}@@{?f.last && !c.last:,}
@@end
@@end
    );

    static Collection collection(String name) {
        return SCHEMA.stream().filter(c -> c.name().equals(name)).findFirst().orElse(null);
    }
@@if db.file

    private final Map<String, List<Map<String, Object>>> data = new HashMap<>();

    Store() throws IOException { Files.createDirectories(Config.DATA); }

    @SuppressWarnings("unchecked")
    private List<Map<String, Object>> load(String name) throws IOException {
        List<Map<String, Object>> rows = data.get(name);
        if (rows == null) {
            Path file = Config.DATA.resolve(name + ".json");
            rows = Files.exists(file) ? (List<Map<String, Object>>) Json.parse(Files.readString(file)) : new ArrayList<>();
            data.put(name, rows);
        }
        return rows;
    }

    private void save(String name) throws IOException {
        Path file = Config.DATA.resolve(name + ".json"), tmp = Config.DATA.resolve(name + ".tmp");
        Files.writeString(tmp, Json.write(data.get(name), ""));
        Files.move(tmp, file, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
    }

    /** Newest first. where: exact matches; q: text that any field may contain. */
    synchronized Page find(String name, Map<String, Object> where, String q, int limit, int offset) throws IOException {
        List<Map<String, Object>> rows = load(name), items = new ArrayList<>();
        long total = 0;
        for (int i = rows.size() - 1; i >= 0; i--) {
            Map<String, Object> r = rows.get(i);
            boolean hit = where.entrySet().stream().allMatch(e -> Objects.equals(r.get(e.getKey()), e.getValue()));
            if (hit && !q.isEmpty()) {
                hit = false;
                for (Field f : collection(name).fields()) hit |= r.get(f.name()) != null && r.get(f.name()).toString().toLowerCase().contains(q.toLowerCase());
            }
            if (!hit) continue;
            if (total >= offset && items.size() < limit) items.add(new LinkedHashMap<>(r));
            total++;
        }
        return new Page(items, total);
    }

    synchronized void insert(String name, Map<String, Object> record) throws IOException {
        load(name).add(new LinkedHashMap<>(record));
        save(name);
    }

    synchronized void update(String name, String id, Map<String, Object> values) throws IOException {
        for (Map<String, Object> r : load(name)) if (id.equals(r.get("id"))) r.putAll(values);
        save(name);
    }

    /** Deletes a record and everything that belongs to it. */
    synchronized void delete(String name, String id) throws IOException {
        for (Collection c : SCHEMA) if (c.parent().equals(name)) for (Map<String, Object> r : new ArrayList<>(load(c.name()))) if (id.equals(r.get("parent_id"))) delete(c.name(), (String) r.get("id"));
        load(name).removeIf(r -> id.equals(r.get("id")));
        save(name);
    }
@@else

    private Connection db;

    Store() throws Exception {
@@if db.sqlite
        Files.createDirectories(Config.DATA);
@@end
        connect();
    }

    private void connect() throws Exception {
@@if db.sqlite
        db = DriverManager.getConnection("jdbc:sqlite:" + Config.DATA.resolve("app.db"));
        for (String sql : Files.readString(Config.ROOT.resolve("database/schema.sql")).split(";")) if (!sql.isBlank()) try (var s = db.createStatement()) { s.executeUpdate(sql); }
@@else
        String host = Config.get("db_host", "@@{db.host}"), port = Config.get("db_port", "@@{db.port}"), name = Config.get("db_name", "@@{db.database}");
@@if db.postgres
        String url = "jdbc:postgresql://" + host + ":" + port + "/" + name;
@@elif db.mysql
        String url = "jdbc:mysql://" + host + ":" + port + "/" + name;
@@elif db.mariadb
        String url = "jdbc:mariadb://" + host + ":" + port + "/" + name;
@@else
        String url = "jdbc:sqlserver://" + host + ":" + port + ";databaseName=" + name + ";encrypt=true;trustServerCertificate=true";
@@end
        db = DriverManager.getConnection(url, Config.get("db_user", "@@{db.user}"), Config.get("db_password", ""));
@@end
    }

    private static List<String> columns(String name) {
@@if auth
        if (name.equals("users")) return List.of("id", "name", "email", "password", "role", "created_at");
@@end
        List<String> cols = new ArrayList<>(List.of("id", "parent_id", "user_id", "author", "created_at"));
        for (Field f : collection(name).fields()) cols.add(f.name());
        return cols;
    }

    private PreparedStatement prepare(String sql, List<Object> args) throws Exception {
        if (!db.isValid(2)) connect(); // the server may have closed an idle connection
        PreparedStatement s = db.prepareStatement(sql);
        for (int i = 0; i < args.size(); i++) {
            Object v = args.get(i);
            if (v instanceof Boolean b) s.setInt(i + 1, b ? 1 : 0);
            else if (v instanceof Long n) s.setLong(i + 1, n);
            else if (v instanceof Double d) s.setDouble(i + 1, d);
            else if (v == null) s.setNull(i + 1, java.sql.Types.DOUBLE); // only numbers can be empty
            else s.setString(i + 1, v.toString());
        }
        return s;
    }

    /** Newest first. where: exact matches; q: text that any field may contain. */
    synchronized Page find(String name, Map<String, Object> where, String q, int limit, int offset) throws Exception {
        List<String> tests = new ArrayList<>(), words = new ArrayList<>(), cols = columns(name);
        List<Object> args = new ArrayList<>(where.values());
        Map<String, String> types = new LinkedHashMap<>();
        for (String k : where.keySet()) tests.add(k + " = ?");
        Collection c = collection(name);
        if (c != null) for (Field f : c.fields()) {
            types.put(f.name(), f.type());
            if (!q.isEmpty() && !f.type().equals("number") && !f.type().equals("bool")) { words.add("LOWER(" + f.name() + ") LIKE ?"); args.add("%" + q.toLowerCase() + "%"); }
        }
        if (!words.isEmpty()) tests.add("(" + String.join(" OR ", words) + ")");
        String cond = tests.isEmpty() ? "" : " WHERE " + String.join(" AND ", tests);
        long total;
        try (PreparedStatement s = prepare("SELECT COUNT(*) FROM " + name + cond, args); ResultSet r = s.executeQuery()) { r.next(); total = r.getLong(1); }
        String page = @@{?db.mssql:"OFFSET " + offset + " ROWS FETCH NEXT " + limit + " ROWS ONLY"}@@{?!db.mssql:"LIMIT " + limit + " OFFSET " + offset};
        List<Map<String, Object>> items = new ArrayList<>();
        try (PreparedStatement s = prepare("SELECT " + String.join(", ", cols) + " FROM " + name + cond + " ORDER BY created_at DESC, id DESC " + page, args); ResultSet r = s.executeQuery()) {
            while (r.next()) {
                Map<String, Object> row = new LinkedHashMap<>();
                for (int i = 0; i < cols.size(); i++) {
                    String type = cols.get(i).equals("created_at") ? "time" : types.getOrDefault(cols.get(i), "text");
                    Object v = switch (type) { case "time" -> r.getLong(i + 1); case "bool" -> r.getInt(i + 1) != 0; case "number" -> r.getDouble(i + 1); default -> r.getString(i + 1); };
                    row.put(cols.get(i), r.wasNull() ? null : v);
                }
                items.add(row);
            }
        }
        return new Page(items, total);
    }

    synchronized void insert(String name, Map<String, Object> record) throws Exception {
        List<String> cols = columns(name);
        List<Object> args = new ArrayList<>();
        for (String c : cols) args.add(record.get(c));
        try (PreparedStatement s = prepare("INSERT INTO " + name + " (" + String.join(", ", cols) + ") VALUES (?" + ", ?".repeat(cols.size() - 1) + ")", args)) { s.executeUpdate(); }
    }

    synchronized void update(String name, String id, Map<String, Object> values) throws Exception {
        List<String> sets = new ArrayList<>();
        List<Object> args = new ArrayList<>();
        for (String c : columns(name)) if (values.containsKey(c)) { sets.add(c + " = ?"); args.add(values.get(c)); }
        if (sets.isEmpty()) return;
        args.add(id);
        try (PreparedStatement s = prepare("UPDATE " + name + " SET " + String.join(", ", sets) + " WHERE id = ?", args)) { s.executeUpdate(); }
    }

    /** Deletes a record and everything that belongs to it. */
    synchronized void delete(String name, String id) throws Exception {
        for (Collection c : SCHEMA) if (c.parent().equals(name)) for (Map<String, Object> r : find(c.name(), Map.of("parent_id", id), "", 100_000, 0).items()) delete(c.name(), (String) r.get("id"));
        try (PreparedStatement s = prepare("DELETE FROM " + name + " WHERE id = ?", List.of(id))) { s.executeUpdate(); }
    }
@@end
}
