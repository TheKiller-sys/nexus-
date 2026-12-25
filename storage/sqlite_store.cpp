#include "storage/sqlite_store.hpp"

#include <sstream>

namespace nexus::storage {
namespace {

constexpr int kSchemaVersion = 1;

const char* kSchema = R"SQL(
CREATE TABLE IF NOT EXISTS meta (
    key   TEXT PRIMARY KEY,
    value TEXT
);
CREATE TABLE IF NOT EXISTS state (
    id         INTEGER PRIMARY KEY CHECK (id = 1),
    saved_at   TEXT,
    payload    TEXT NOT NULL,
    neural     TEXT
);
CREATE TABLE IF NOT EXISTS concepts (
    id         INTEGER PRIMARY KEY,
    name       TEXT NOT NULL,
    canonical  TEXT,
    kind       TEXT,
    sense      TEXT,
    confidence REAL,
    mass       REAL,
    features   TEXT
);
CREATE INDEX IF NOT EXISTS idx_concepts_canonical ON concepts(canonical);
CREATE INDEX IF NOT EXISTS idx_concepts_name ON concepts(name);
CREATE TABLE IF NOT EXISTS relations (
    id         INTEGER PRIMARY KEY,
    from_id    INTEGER NOT NULL,
    to_id      INTEGER NOT NULL,
    kind       TEXT,
    label      TEXT,
    weight     REAL,
    confidence REAL
);
CREATE INDEX IF NOT EXISTS idx_relations_from ON relations(from_id);
CREATE INDEX IF NOT EXISTS idx_relations_to ON relations(to_id);
CREATE TABLE IF NOT EXISTS rules (
    id           INTEGER PRIMARY KEY,
    antecedents  TEXT,
    consequent   INTEGER,
    support      INTEGER,
    refutations  INTEGER
);
CREATE TABLE IF NOT EXISTS events (
    id        INTEGER PRIMARY KEY AUTOINCREMENT,
    at_ms     INTEGER,
    kind      TEXT,
    detail    TEXT
);
CREATE TABLE IF NOT EXISTS web_documents (
    id           INTEGER PRIMARY KEY AUTOINCREMENT,
    url          TEXT,
    title        TEXT,
    content_hash TEXT UNIQUE,
    fetched_at   INTEGER,
    learned      INTEGER
);
)SQL";

}  // namespace

bool SqliteStore::open(const std::string& path) {
    if (!db_.open(path)) return false;
    schemaReady_ = false;
    return true;
}

int SqliteStore::schema_version() const {
    if (!db_.is_open()) return 0;
    SqliteDb::Statement st(db_, "PRAGMA user_version;");
    if (st.row()) return static_cast<int>(st.column_int(0));
    return 0;
}

bool SqliteStore::ensure_schema() {
    if (!db_.is_open()) return false;
    if (schemaReady_) return true;
    if (!db_.exec(kSchema)) return false;
    // PRAGMA does not accept a bound parameter, so the version is interpolated
    // from a compile-time constant (never user input).
    db_.exec("PRAGMA user_version = " + std::to_string(kSchemaVersion) + ";");
    schemaReady_ = true;
    return true;
}

bool SqliteStore::save_state(const std::string& stateText, const std::string& neuralText,
                             const std::string& savedAt,
                             const std::vector<ConceptRow>& concepts,
                             const std::vector<RelationRow>& relations,
                             const std::vector<RuleRow>& rules) {
    if (!ensure_schema()) return false;
    if (!db_.begin()) return false;

    auto fail = [&]() {
        db_.rollback();
        return false;
    };

    {
        SqliteDb::Statement st(db_,
            "INSERT INTO state(id, saved_at, payload, neural) VALUES(1, ?, ?, ?) "
            "ON CONFLICT(id) DO UPDATE SET saved_at=excluded.saved_at, "
            "payload=excluded.payload, neural=excluded.neural;");
        if (!st.ok()) return fail();
        st.bind_text(1, savedAt);
        st.bind_text(2, stateText);
        st.bind_text(3, neuralText);
        if (!st.run()) return fail();
    }
    if (!db_.exec("DELETE FROM concepts;")) return fail();
    if (!db_.exec("DELETE FROM relations;")) return fail();
    if (!db_.exec("DELETE FROM rules;")) return fail();

    {
        SqliteDb::Statement st(db_,
            "INSERT INTO concepts(id,name,canonical,kind,sense,confidence,mass,features) "
            "VALUES(?,?,?,?,?,?,?,?);");
        if (!st.ok()) return fail();
        for (const auto& c : concepts) {
            st.reset();
            st.bind_int(1, static_cast<std::int64_t>(c.id));
            st.bind_text(2, c.name);
            st.bind_text(3, c.canonical);
            st.bind_text(4, c.kind);
            st.bind_text(5, c.sense);
            st.bind_double(6, c.confidence);
            st.bind_double(7, c.mass);
            st.bind_text(8, c.features);
            if (!st.run()) return fail();
        }
    }
    {
        SqliteDb::Statement st(db_,
            "INSERT INTO relations(id,from_id,to_id,kind,label,weight,confidence) "
            "VALUES(?,?,?,?,?,?,?);");
        if (!st.ok()) return fail();
        for (const auto& r : relations) {
            st.reset();
            st.bind_int(1, static_cast<std::int64_t>(r.id));
            st.bind_int(2, static_cast<std::int64_t>(r.from));
            st.bind_int(3, static_cast<std::int64_t>(r.to));
            st.bind_text(4, r.kind);
            st.bind_text(5, r.label);
            st.bind_double(6, r.weight);
            st.bind_double(7, r.confidence);
            if (!st.run()) return fail();
        }
    }
    {
        SqliteDb::Statement st(db_,
            "INSERT INTO rules(id,antecedents,consequent,support,refutations) "
            "VALUES(?,?,?,?,?);");
        if (!st.ok()) return fail();
        for (const auto& r : rules) {
            st.reset();
            st.bind_int(1, static_cast<std::int64_t>(r.id));
            st.bind_text(2, r.antecedents);
            st.bind_int(3, static_cast<std::int64_t>(r.consequent));
            st.bind_int(4, static_cast<std::int64_t>(r.support));
            st.bind_int(5, static_cast<std::int64_t>(r.refutations));
            if (!st.run()) return fail();
        }
    }
    if (!db_.commit()) {
        db_.rollback();
        return false;
    }
    return true;
}

bool SqliteStore::load_state(std::string& stateText, std::string& neuralText) const {
    if (!db_.is_open()) return false;
    SqliteDb::Statement st(db_, "SELECT payload, neural FROM state WHERE id = 1;");
    if (!st.row()) return false;
    stateText = st.column_text(0);
    neuralText = st.column_text(1);
    return !stateText.empty();
}

bool SqliteStore::log_event(const std::string& kind, const std::string& detail,
                            std::int64_t atMs) {
    if (!ensure_schema()) return false;
    SqliteDb::Statement st(db_, "INSERT INTO events(at_ms,kind,detail) VALUES(?,?,?);");
    if (!st.ok()) return false;
    st.bind_int(1, atMs);
    st.bind_text(2, kind);
    st.bind_text(3, detail);
    return st.run();
}

bool SqliteStore::has_web_document(const std::string& contentHash) const {
    if (!db_.is_open() || contentHash.empty()) return false;
    SqliteDb::Statement st(db_, "SELECT 1 FROM web_documents WHERE content_hash = ? LIMIT 1;");
    if (!st.ok()) return false;
    st.bind_text(1, contentHash);
    return st.row();
}

bool SqliteStore::record_web_document(const std::string& url, const std::string& title,
                                      const std::string& contentHash, int learned,
                                      std::int64_t fetchedAtMs) {
    if (!ensure_schema()) return false;
    SqliteDb::Statement st(db_,
        "INSERT INTO web_documents(url,title,content_hash,fetched_at,learned) "
        "VALUES(?,?,?,?,?) ON CONFLICT(content_hash) DO UPDATE SET "
        "learned=excluded.learned, fetched_at=excluded.fetched_at;");
    if (!st.ok()) return false;
    st.bind_text(1, url);
    st.bind_text(2, title);
    st.bind_text(3, contentHash);
    st.bind_int(4, fetchedAtMs);
    st.bind_int(5, learned);
    return st.run();
}

std::vector<WebDocumentRow> SqliteStore::web_documents(int limit) const {
    std::vector<WebDocumentRow> out;
    if (!db_.is_open()) return out;
    SqliteDb::Statement st(db_,
        "SELECT id,url,title,content_hash,fetched_at,learned FROM web_documents "
        "ORDER BY fetched_at DESC LIMIT ?;");
    if (!st.ok()) return out;
    st.bind_int(1, limit);
    while (st.row()) {
        WebDocumentRow r;
        r.id = st.column_int(0);
        r.url = st.column_text(1);
        r.title = st.column_text(2);
        r.contentHash = st.column_text(3);
        r.fetchedAtMs = st.column_int(4);
        r.learned = static_cast<int>(st.column_int(5));
        out.push_back(std::move(r));
    }
    return out;
}

std::int64_t SqliteStore::row_count(const std::string& table) const {
    if (!db_.is_open()) return 0;
    // Table name cannot be bound; restrict to an allow-list so no caller can
    // smuggle SQL through this path.
    if (table != "concepts" && table != "relations" && table != "rules" &&
        table != "events" && table != "web_documents") {
        return 0;
    }
    SqliteDb::Statement st(db_, "SELECT COUNT(*) FROM " + table + ";");
    if (!st.row()) return 0;
    return st.column_int(0);
}

}  // namespace nexus::storage
