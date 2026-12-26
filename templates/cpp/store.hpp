// store.hpp - storage. The rest of the app only uses the class Store.
@@if db.file
// Records live in one JSON file per collection inside data/. Writes are atomic.
@@else
// SQL is built from the schema table; values always travel as parameters.
@@end
// It is not thread-safe on purpose: the server calls it while holding its lock.
#pragma once
#include "json.hpp"

#include <memory>

struct Field { std::string name, type; bool required; };
/// One kind of record and who may do what with it.
struct Collection { std::string name, read, create, parent; std::vector<Field> fields; };

const std::vector<Collection> &schema();
const Collection *collection(const std::string &name);
fs::path data_dir();

class Store {
public:
    struct Page { std::vector<Json> items; long total = 0; };

    Store();
    ~Store();
    /// Newest first. where: exact matches; q: text that any field may contain.
    Page find(const std::string &name, const Args &where, const std::string &q = "", long limit = 1, long offset = 0);
    void insert(const std::string &name, const Json &record);
    void update(const std::string &name, const std::string &id, const Json &values);
    void remove(const std::string &name, const std::string &id);    ///< also removes everything that belongs to it

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
