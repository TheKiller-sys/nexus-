#pragma once

#include <cstdint>
#include <string>

struct sqlite3;
struct sqlite3_stmt;

namespace nexus::storage {

/// Thin RAII wrapper over the SQLite C API (vendored amalgamation).
///
/// It does not know anything about NEXUS: it only exposes open/exec/prepared
/// statements/transactions. Everything domain-specific lives in the caller.
class SqliteDb {
public:
    SqliteDb() = default;
    ~SqliteDb();

    SqliteDb(const SqliteDb&) = delete;
    SqliteDb& operator=(const SqliteDb&) = delete;

    /// Opens (creating if needed) the database file. Returns false and records
    /// the error when the path is not usable.
    bool open(const std::string& path);
    void close();
    [[nodiscard]] bool is_open() const noexcept { return db_ != nullptr; }

    /// Runs one or more SQL statements. Returns false with `error()` filled.
    bool exec(const std::string& sql);

    bool begin();
    bool commit();
    void rollback();

    [[nodiscard]] std::int64_t last_insert_rowid() const;
    [[nodiscard]] std::int64_t changes() const;
    [[nodiscard]] const std::string& error() const noexcept { return error_; }

    /// Prepared statement. Usage:
    ///   SqliteDb::Statement s(db, "INSERT INTO t VALUES(?,?)");
    ///   s.bind_int(1, 7); s.bind_text(2, "x"); s.step();
    class Statement {
    public:
        Statement(SqliteDb& db, const std::string& sql);
        ~Statement();

        Statement(const Statement&) = delete;
        Statement& operator=(const Statement&) = delete;

        [[nodiscard]] bool ok() const noexcept { return stmt_ != nullptr; }
        void bind_int(int index, std::int64_t value);
        void bind_double(int index, double value);
        void bind_text(int index, const std::string& value);
        void bind_blob(int index, const std::string& value);

        /// Advances the statement. Returns true when a result row is available.
        bool row();
        /// Executes a statement that returns no rows. Returns true on success.
        bool run();

        [[nodiscard]] std::int64_t column_int(int index) const;
        [[nodiscard]] double column_double(int index) const;
        [[nodiscard]] std::string column_text(int index) const;
        [[nodiscard]] std::string column_blob(int index) const;

        void reset();
        [[nodiscard]] const std::string& error() const noexcept { return db_.error(); }

    private:
        SqliteDb& db_;
        sqlite3_stmt* stmt_{nullptr};
        std::string sql_;
    };

private:
    sqlite3* db_{nullptr};
    std::string error_;
};

}  // namespace nexus::storage
