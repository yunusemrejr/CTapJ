// store.cpp - see store.hpp.
#include "store.hpp"

#include <iostream>
@@if db.sqlite
#include <sqlite3.h>
@@elif db.odbc
#ifdef _WIN32
#include <windows.h>
#endif
#include <sql.h>
#include <sqlext.h>
@@end

const std::vector<Collection> &schema() {
    static const std::vector<Collection> table = {
@@for c in collections
        {"@@{c.name}", "@@{c.read}", "@@{c.create}", "@@{c.parent}", {
@@for f in c.fields
            {"@@{f.name}", "@@{f.type}", @@{?f.required:true}@@{?!f.required:false}},
@@end
        }},
@@end
    };
    return table;
}
const Collection *collection(const std::string &name) {
    for (const auto &c : schema()) if (c.name == name) return &c;
    return nullptr;
}
fs::path data_dir() { return env("APP_DATA_DIR", (root() / "data").string()); }
@@if db.file

struct Store::Impl {
    std::map<std::string, Json> tables;               // loaded on first use

    std::vector<std::pair<std::string, Json>> &rows(const std::string &name) {
        auto at = tables.find(name);
        if (at == tables.end()) {
            const fs::path file = data_dir() / (name + ".json");
            at = tables.emplace(name, fs::exists(file) ? Json::parse(read_file(file)) : Json(Json::Array)).first;
        }
        return at->second.items;
    }
    void save(const std::string &name) { rows(name); write_file(data_dir() / (name + ".json"), tables[name].write()); }
};
Store::Store() : impl(std::make_unique<Impl>()) { fs::create_directories(data_dir()); }
Store::~Store() = default;

Store::Page Store::find(const std::string &name, const Args &where, const std::string &q, long limit, long offset) {
    Page out;
    const Collection *c = collection(name);
    const auto &rows = impl->rows(name);
    for (auto r = rows.rbegin(); r != rows.rend(); ++r) {
        const Json &record = r->second;
        bool hit = std::all_of(where.begin(), where.end(), [&](const auto &w) { return record.get(w.first) == w.second; });
        if (hit && c && !q.empty()) hit = std::any_of(c->fields.begin(), c->fields.end(), [&](const Field &f) { return contains(lower(record.get(f.name)), lower(q)); });
        if (!hit) continue;
        if (out.total >= offset && static_cast<long>(out.items.size()) < limit) out.items.push_back(record);
        out.total++;
    }
    return out;
}
void Store::insert(const std::string &name, const Json &record) {
    impl->rows(name).emplace_back("", record);
    impl->save(name);
}
void Store::update(const std::string &name, const std::string &id, const Json &values) {
    for (auto &r : impl->rows(name)) if (r.second.get("id") == id) for (const auto &[k, v] : values.items) r.second.set(k, v);
    impl->save(name);
}
void Store::remove(const std::string &name, const std::string &id) {
    for (const auto &c : schema()) if (c.parent == name) {
        std::vector<std::string> kids;
        for (const auto &r : impl->rows(c.name)) if (r.second.get("parent_id") == id) kids.push_back(r.second.get("id"));
        for (const auto &kid : kids) remove(c.name, kid);
    }
    auto &rows = impl->rows(name);
    rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const auto &r) { return r.second.get("id") == id; }), rows.end());
    impl->save(name);
}
@@else

namespace {
enum class Kind { Text, Int, Number, Bool };
struct Value { Kind kind; std::string text; bool null = false; };

Kind kind_of(const std::string &table, const std::string &column) {
    if (column == "created_at") return Kind::Int;
    if (const Collection *c = collection(table)) for (const auto &f : c->fields) if (f.name == column) return f.type == "number" ? Kind::Number : f.type == "bool" ? Kind::Bool : Kind::Text;
    return Kind::Text;
}
std::vector<std::string> columns(const std::string &table) {
@@if auth
    if (table == "users") return {"id", "name", "email", "password", "role", "created_at"};
@@end
    std::vector<std::string> out = {"id", "parent_id", "user_id", "author", "created_at"};
    if (const Collection *c = collection(table)) for (const auto &f : c->fields) out.push_back(f.name);
    return out;
}
Value member(const std::string &table, const std::string &column, const Json &record) {
    const Kind k = kind_of(table, column);
    const std::string v = record.get(column);
    return {k, k == Kind::Bool ? (v == "true" ? "1" : "0") : v, k == Kind::Number && v.empty()};
}
Json cell(Kind k, const char *text) {
    if (k == Kind::Bool) return Json::flag(text && std::strcmp(text, "0") != 0);
    if (k == Kind::Text) return Json::str(text ? text : "");
    return text ? Json(Json::Number, text) : Json();
}
} // namespace

struct Store::Impl {
@@if db.sqlite
    sqlite3 *db = nullptr;

    Impl() {
        fs::create_directories(data_dir());
        if (sqlite3_open((data_dir() / "app.db").string().c_str(), &db) != SQLITE_OK || sqlite3_exec(db, read_file(root() / "database" / "schema.sql").c_str(), nullptr, nullptr, nullptr) != SQLITE_OK) throw Problem(std::string("database: ") + sqlite3_errmsg(db), 500);
    }
    ~Impl() { sqlite3_close(db); }
    Impl(const Impl &) = delete;
    Impl &operator=(const Impl &) = delete;

    /// Runs one statement and returns its rows as objects with the given column names.
    std::vector<Json> query(const std::string &sql, const std::vector<Value> &args, const std::string &table = "", const std::vector<std::string> &names = {}) {
        sqlite3_stmt *raw = nullptr;
        if (sqlite3_prepare_v2(db, sql.c_str(), -1, &raw, nullptr) != SQLITE_OK) throw Problem(std::string("database: ") + sqlite3_errmsg(db), 500);
        const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> s(raw, sqlite3_finalize);
        int n = 0;
        for (const auto &a : args) {
            n++;
            if (a.null) sqlite3_bind_null(raw, n);
            else if (a.kind == Kind::Text) sqlite3_bind_text(raw, n, a.text.c_str(), static_cast<int>(a.text.size()), SQLITE_TRANSIENT);
            else if (a.kind == Kind::Number) sqlite3_bind_double(raw, n, std::strtod(a.text.c_str(), nullptr));
            else sqlite3_bind_int64(raw, n, std::strtoll(a.text.c_str(), nullptr, 10));
        }
        std::vector<Json> rows;
        int step;
        while ((step = sqlite3_step(raw)) == SQLITE_ROW) {
            Json row(Json::Object);
            for (std::size_t i = 0; i < names.size(); i++) {
                const Kind k = kind_of(table, names[i]);
                const auto *text = reinterpret_cast<const char *>(sqlite3_column_text(raw, static_cast<int>(i)));
                char number[40];
                if (k == Kind::Number && text) { std::snprintf(number, sizeof number, "%.15g", sqlite3_column_double(raw, static_cast<int>(i))); text = number; }
                row.set(names[i], cell(k, text));
            }
            rows.push_back(std::move(row));
        }
        if (step != SQLITE_DONE) throw Problem(std::string("database: ") + sqlite3_errmsg(db), 500);
        return rows;
    }
@@else
    SQLHENV env_handle = nullptr;
    SQLHDBC link = nullptr;

    Impl() {
        fs::create_directories(data_dir());
        SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &env_handle);
        SQLSetEnvAttr(env_handle, SQL_ATTR_ODBC_VERSION, reinterpret_cast<SQLPOINTER>(SQL_OV_ODBC3), 0);
        open();
    }
    ~Impl() { shut(); SQLFreeHandle(SQL_HANDLE_ENV, env_handle); }
    Impl(const Impl &) = delete;
    Impl &operator=(const Impl &) = delete;

    static std::string explain(SQLSMALLINT type, SQLHANDLE h) {
        SQLCHAR state[6], text[512] = "";
        SQLINTEGER code;
        SQLSMALLINT n;
        SQLGetDiagRec(type, h, 1, state, &code, text, sizeof text, &n);
        return "database: " + std::string(reinterpret_cast<char *>(text));
    }
    void shut() { if (link) { SQLDisconnect(link); SQLFreeHandle(SQL_HANDLE_DBC, link); link = nullptr; } }
    void open() {
        std::string c = "Driver={" + config("db_driver") + "};Server=" + config("db_host", "@@{db.host}") + "@@{?db.mssql:,}@@{?!db.mssql:;Port=}" + config("db_port", "@@{db.port}") + ";Database=" + config("db_name", "@@{db.database}") + ";Uid=" + config("db_user", "@@{db.user}") + ";Pwd={" + config("db_password") + "};@@{?db.mssql:TrustServerCertificate=yes;}@@{?db.my:CharSet=utf8mb4;}";
        SQLCHAR out[1024];
        SQLSMALLINT n;
        shut();
        SQLAllocHandle(SQL_HANDLE_DBC, env_handle, &link);
        if (!SQL_SUCCEEDED(SQLDriverConnect(link, nullptr, reinterpret_cast<SQLCHAR *>(c.data()), SQL_NTS, out, sizeof out, &n, SQL_DRIVER_NOPROMPT))) throw Problem(explain(SQL_HANDLE_DBC, link), 500);
    }
    /// Runs one statement and returns its rows as objects with the given column names.
    std::vector<Json> query(std::string sql, const std::vector<Value> &args, const std::string &table = "", const std::vector<std::string> &names = {}, bool again = true) {
        SQLHSTMT s = nullptr;
        SQLAllocHandle(SQL_HANDLE_STMT, link, &s);
        const std::shared_ptr<void> guard(s, [](void *h) { SQLFreeHandle(SQL_HANDLE_STMT, h); });
        std::vector<SQLLEN> size(args.size());
        for (std::size_t i = 0; i < args.size(); i++) {
            const Value &a = args[i];
            const auto n = static_cast<SQLLEN>(a.text.size());
            size[i] = a.null ? SQL_NULL_DATA : n;
            const SQLSMALLINT type = a.kind == Kind::Number ? SQL_DOUBLE : a.kind == Kind::Int ? SQL_BIGINT : a.kind == Kind::Bool ? SQL_SMALLINT : n < 250 ? SQL_VARCHAR : SQL_WLONGVARCHAR;
            SQLBindParameter(s, static_cast<SQLUSMALLINT>(i + 1), SQL_PARAM_INPUT, SQL_C_CHAR, type, static_cast<SQLULEN>(std::max<SQLLEN>(n, 1)), 0, const_cast<char *>(a.text.c_str()), n, &size[i]);
        }
        if (!SQL_SUCCEEDED(SQLExecDirect(s, reinterpret_cast<SQLCHAR *>(sql.data()), SQL_NTS))) {
            SQLUINTEGER dead = SQL_CD_FALSE;
            const std::string message = explain(SQL_HANDLE_STMT, s);
            SQLGetConnectAttr(link, SQL_ATTR_CONNECTION_DEAD, &dead, 0, nullptr);
            if (dead != SQL_CD_TRUE || !again) throw Problem(message, 500);
            open();                                         // the server had closed an idle connection
            return query(std::move(sql), args, table, names, false);
        }
        std::vector<Json> rows;
        while (!names.empty() && SQL_SUCCEEDED(SQLFetch(s))) {
            Json row(Json::Object);
            for (std::size_t i = 0; i < names.size(); i++) {
                std::string text;
                char part[4096];
                SQLLEN got = 0;
                bool null = false;
                while (!null && SQL_SUCCEEDED(SQLGetData(s, static_cast<SQLUSMALLINT>(i + 1), SQL_C_CHAR, part, sizeof part, &got))) { null = got == SQL_NULL_DATA; if (!null) text += part; }
                row.set(names[i], cell(kind_of(table, names[i]), null ? nullptr : text.c_str()));
            }
            rows.push_back(std::move(row));
        }
        return rows;
    }
@@end
};
Store::Store() : impl(std::make_unique<Impl>()) {}
Store::~Store() = default;

Store::Page Store::find(const std::string &name, const Args &where, const std::string &q, long limit, long offset) {
    std::vector<std::string> tests, words;
    std::vector<Value> args;
    for (const auto &[k, v] : where) { tests.push_back(k + " = ?"); args.push_back({Kind::Text, v}); }
    if (const Collection *c = collection(name); c && !q.empty()) for (const auto &f : c->fields) if (kind_of(name, f.name) == Kind::Text) { words.push_back("LOWER(" + f.name + ") LIKE ?"); args.push_back({Kind::Text, "%" + lower(q) + "%"}); }
    if (!words.empty()) tests.push_back("(" + join(words, " OR ") + ")");
    const std::string cond = " FROM " + name + (tests.empty() ? "" : " WHERE " + join(tests, " AND "));
    Page out;
    // The count is read under the name created_at because that is a whole-number column.
    out.total = std::strtol(impl->query("SELECT COUNT(*)" + cond, args, name, {"created_at"}).at(0).get("created_at").c_str(), nullptr, 10);
@@if db.mssql
    const std::string page = "OFFSET " + std::to_string(offset) + " ROWS FETCH NEXT " + std::to_string(limit) + " ROWS ONLY";
@@else
    const std::string page = "LIMIT " + std::to_string(limit) + " OFFSET " + std::to_string(offset);
@@end
    out.items = impl->query("SELECT " + join(columns(name), ", ") + cond + " ORDER BY created_at DESC, id DESC " + page, args, name, columns(name));
    return out;
}
void Store::insert(const std::string &name, const Json &record) {
    const auto cols = columns(name);
    std::vector<Value> args;
    for (const auto &c : cols) args.push_back(member(name, c, record));
    impl->query("INSERT INTO " + name + " (" + join(cols, ", ") + ") VALUES (" + join(std::vector<std::string>(cols.size(), "?"), ", ") + ")", args);
}
void Store::update(const std::string &name, const std::string &id, const Json &values) {
    std::vector<std::string> sets;
    std::vector<Value> args;
    for (const auto &item : values.items) { sets.push_back(item.first + " = ?"); args.push_back(member(name, item.first, values)); }
    if (sets.empty()) return;
    args.push_back({Kind::Text, id});
    impl->query("UPDATE " + name + " SET " + join(sets, ", ") + " WHERE id = ?", args);
}
void Store::remove(const std::string &name, const std::string &id) {
    for (const auto &c : schema()) if (c.parent == name) for (const auto &kid : find(c.name, {{"parent_id", id}}, "", 100000).items) remove(c.name, kid.get("id"));
    impl->query("DELETE FROM " + name + " WHERE id = ?", {{Kind::Text, id}});
}
@@end
