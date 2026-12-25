#include "lm/lm_store.hpp"

#include <ctime>

namespace nexus::lm {
namespace {

/// UTC timestamp in ISO-8601. Portable: gmtime_r on POSIX, gmtime_s on Windows.
std::string iso_now() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char buf[32];
    if (std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm) == 0) return "1970-01-01T00:00:00Z";
    return std::string(buf);
}

}  // namespace

bool LmStore::open(const std::string& path) {
    schemaReady_ = false;
    return db_.open(path);
}

bool LmStore::ensure_schema() {
    if (!db_.is_open()) return false;
    if (schemaReady_) return true;

    const char* ddl =
        "CREATE TABLE IF NOT EXISTS lm_models ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  created_at TEXT NOT NULL,"
        "  vocab INTEGER NOT NULL,"
        "  params INTEGER NOT NULL,"
        "  tokens_seen INTEGER NOT NULL DEFAULT 0,"
        "  perplexity REAL,"
        "  note TEXT,"
        "  blob BLOB NOT NULL"
        ");"
        "CREATE INDEX IF NOT EXISTS idx_lm_models_created ON lm_models(created_at);";
    if (!db_.exec(ddl)) return false;
    schemaReady_ = true;
    return true;
}

std::int64_t LmStore::save(const std::string& blob, std::size_t vocab, std::size_t parameters,
                           std::uint64_t tokensSeen, double perplexity,
                           const std::string& note) {
    if (!ensure_schema()) return 0;
    if (blob.empty()) return 0;

    storage::SqliteDb::Statement stmt(
        db_, "INSERT INTO lm_models(created_at, vocab, params, tokens_seen, perplexity, note, blob) "
             "VALUES(?,?,?,?,?,?,?);");
    if (!stmt.ok()) return 0;

    stmt.bind_text(1, iso_now());
    stmt.bind_int(2, static_cast<std::int64_t>(vocab));
    stmt.bind_int(3, static_cast<std::int64_t>(parameters));
    stmt.bind_int(4, static_cast<std::int64_t>(tokensSeen));
    stmt.bind_double(5, perplexity);
    stmt.bind_text(6, note);
    stmt.bind_blob(7, blob);
    if (!stmt.run()) return 0;
    return db_.last_insert_rowid();
}

std::optional<LmRecord> LmStore::latest() const {
    if (!db_.is_open()) return std::nullopt;
    storage::SqliteDb::Statement stmt(
        db_, "SELECT id, created_at, vocab, params, tokens_seen, perplexity, note, blob "
             "FROM lm_models ORDER BY id DESC LIMIT 1;");
    if (!stmt.ok()) return std::nullopt;
    if (!stmt.row()) return std::nullopt;

    LmRecord rec;
    rec.id = stmt.column_int(0);
    rec.createdAt = stmt.column_text(1);
    rec.vocab = static_cast<std::size_t>(stmt.column_int(2));
    rec.parameters = static_cast<std::size_t>(stmt.column_int(3));
    rec.tokensSeen = static_cast<std::uint64_t>(stmt.column_int(4));
    rec.perplexity = stmt.column_double(5);
    rec.note = stmt.column_text(6);
    rec.blob = stmt.column_blob(7);
    return rec;
}

std::optional<LmRecord> LmStore::by_id(std::int64_t id) const {
    if (!db_.is_open()) return std::nullopt;
    storage::SqliteDb::Statement stmt(
        db_, "SELECT id, created_at, vocab, params, tokens_seen, perplexity, note, blob "
             "FROM lm_models WHERE id = ? LIMIT 1;");
    if (!stmt.ok()) return std::nullopt;
    stmt.bind_int(1, id);
    if (!stmt.row()) return std::nullopt;

    LmRecord rec;
    rec.id = stmt.column_int(0);
    rec.createdAt = stmt.column_text(1);
    rec.vocab = static_cast<std::size_t>(stmt.column_int(2));
    rec.parameters = static_cast<std::size_t>(stmt.column_int(3));
    rec.tokensSeen = static_cast<std::uint64_t>(stmt.column_int(4));
    rec.perplexity = stmt.column_double(5);
    rec.note = stmt.column_text(6);
    rec.blob = stmt.column_blob(7);
    return rec;
}

std::int64_t LmStore::count() const {
    if (!db_.is_open()) return 0;
    storage::SqliteDb::Statement stmt(db_, "SELECT COUNT(*) FROM lm_models;");
    if (!stmt.ok()) return 0;
    if (!stmt.row()) return 0;
    return stmt.column_int(0);
}

}  // namespace nexus::lm
