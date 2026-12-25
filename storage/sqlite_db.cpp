#include "storage/sqlite_db.hpp"

#include "sqlite3.h"

namespace nexus::storage {

SqliteDb::~SqliteDb() { close(); }

bool SqliteDb::open(const std::string& path) {
    close();
    error_.clear();
    const int rc = sqlite3_open_v2(path.c_str(), &db_,
                                   SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    if (rc != SQLITE_OK) {
        error_ = db_ ? sqlite3_errmsg(db_) : "no se pudo abrir la base de datos";
        close();
        return false;
    }
    // WAL keeps a concurrent reader from blocking writes; both pragmas are
    // best-effort and must not fail the open.
    sqlite3_exec(db_, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
    sqlite3_exec(db_, "PRAGMA synchronous=NORMAL;", nullptr, nullptr, nullptr);
    sqlite3_exec(db_, "PRAGMA foreign_keys=ON;", nullptr, nullptr, nullptr);
    return true;
}

void SqliteDb::close() {
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

bool SqliteDb::exec(const std::string& sql) {
    if (!db_) {
        error_ = "base de datos no abierta";
        return false;
    }
    char* err = nullptr;
    const int rc = sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &err);
    if (rc != SQLITE_OK) {
        error_ = err ? err : sqlite3_errmsg(db_);
        if (err) sqlite3_free(err);
        return false;
    }
    error_.clear();
    return true;
}

bool SqliteDb::begin() { return exec("BEGIN IMMEDIATE;"); }
bool SqliteDb::commit() { return exec("COMMIT;"); }
void SqliteDb::rollback() { exec("ROLLBACK;"); }

std::int64_t SqliteDb::last_insert_rowid() const {
    return db_ ? static_cast<std::int64_t>(sqlite3_last_insert_rowid(db_)) : 0;
}

std::int64_t SqliteDb::changes() const {
    return db_ ? static_cast<std::int64_t>(sqlite3_changes(db_)) : 0;
}

// ---------------------------------------------------------------------------
// Statement
// ---------------------------------------------------------------------------

SqliteDb::Statement::Statement(SqliteDb& db, const std::string& sql)
    : db_(db), sql_(sql) {
    if (!db_.db_) {
        db_.error_ = "base de datos no abierta";
        return;
    }
    const int rc = sqlite3_prepare_v2(db_.db_, sql.c_str(), -1, &stmt_, nullptr);
    if (rc != SQLITE_OK) {
        db_.error_ = sqlite3_errmsg(db_.db_);
        stmt_ = nullptr;
    }
}

SqliteDb::Statement::~Statement() {
    if (stmt_) sqlite3_finalize(stmt_);
}

void SqliteDb::Statement::bind_int(int index, std::int64_t value) {
    if (stmt_) sqlite3_bind_int64(stmt_, index, value);
}

void SqliteDb::Statement::bind_double(int index, double value) {
    if (stmt_) sqlite3_bind_double(stmt_, index, value);
}

void SqliteDb::Statement::bind_text(int index, const std::string& value) {
    if (stmt_) {
        sqlite3_bind_text(stmt_, index, value.c_str(), static_cast<int>(value.size()),
                          SQLITE_TRANSIENT);
    }
}

void SqliteDb::Statement::bind_blob(int index, const std::string& value) {
    if (stmt_) {
        sqlite3_bind_blob(stmt_, index, value.data(), static_cast<int>(value.size()),
                          SQLITE_TRANSIENT);
    }
}

bool SqliteDb::Statement::row() {
    if (!stmt_) return false;
    const int rc = sqlite3_step(stmt_);
    if (rc == SQLITE_ROW) return true;
    if (rc != SQLITE_DONE) db_.error_ = sqlite3_errmsg(db_.db_);
    return false;
}

bool SqliteDb::Statement::run() {
    if (!stmt_) return false;
    const int rc = sqlite3_step(stmt_);
    if (rc == SQLITE_DONE || rc == SQLITE_ROW) return true;
    db_.error_ = sqlite3_errmsg(db_.db_);
    return false;
}

std::int64_t SqliteDb::Statement::column_int(int index) const {
    return stmt_ ? static_cast<std::int64_t>(sqlite3_column_int64(stmt_, index)) : 0;
}

double SqliteDb::Statement::column_double(int index) const {
    return stmt_ ? sqlite3_column_double(stmt_, index) : 0.0;
}

std::string SqliteDb::Statement::column_text(int index) const {
    if (!stmt_) return {};
    const unsigned char* p = sqlite3_column_text(stmt_, index);
    if (!p) return {};
    const int n = sqlite3_column_bytes(stmt_, index);
    return std::string(reinterpret_cast<const char*>(p), static_cast<std::size_t>(n));
}

std::string SqliteDb::Statement::column_blob(int index) const {
    if (!stmt_) return {};
    const void* p = sqlite3_column_blob(stmt_, index);
    if (!p) return {};
    const int n = sqlite3_column_bytes(stmt_, index);
    return std::string(static_cast<const char*>(p), static_cast<std::size_t>(n));
}

void SqliteDb::Statement::reset() {
    if (stmt_) {
        sqlite3_reset(stmt_);
        sqlite3_clear_bindings(stmt_);
    }
}

}  // namespace nexus::storage
