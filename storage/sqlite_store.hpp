#pragma once

#include "storage/sqlite_db.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace nexus::storage {

/// Normalized mirror rows. The state blob guarantees an exact round-trip; these
/// tables are what make the database queryable (concept lookups, event log,
/// web provenance) without parsing the blob back.
struct ConceptRow {
    std::uint64_t id{0};
    std::string name;
    std::string canonical;
    std::string kind;
    std::string sense;
    double confidence{0.0};
    double mass{0.0};
    std::string features;  ///< comma separated key:weight

    std::uint64_t neighborSeed{0};
};

struct RelationRow {
    std::uint64_t id{0};
    std::uint64_t from{0};
    std::uint64_t to{0};
    std::string kind;
    std::string label;
    double weight{1.0};
    double confidence{0.5};
};

struct RuleRow {
    std::uint64_t id{0};
    std::string antecedents;  ///< comma separated ids
    std::uint64_t consequent{0};
    std::uint64_t support{0};
    std::uint64_t refutations{0};
};

struct WebDocumentRow {
    std::int64_t id{0};
    std::string url;
    std::string title;
    std::string contentHash;
    std::int64_t fetchedAtMs{0};
    int learned{0};
};

/// The database NEXUS writes everything it learns to.
///
/// It owns the SQLite file and nothing else: all domain logic stays outside.
/// The schema version is tracked with PRAGMA user_version so older files can
/// be detected instead of silently corrupted.
class SqliteStore {
public:
    SqliteStore() = default;

    bool open(const std::string& path);
    void close() { db_.close(); }
    [[nodiscard]] bool is_open() const noexcept { return db_.is_open(); }
    [[nodiscard]] const std::string& error() const noexcept { return db_.error(); }

    /// Creates tables/indexes if missing and stamps the schema version.
    bool ensure_schema();
    [[nodiscard]] int schema_version() const;

    /// Persists the exact blob produced by Nexus::save() plus the neural blob.
    /// Single transaction: a partial write can never leave the file torn.
    bool save_state(const std::string& stateText, const std::string& neuralText,
                    const std::string& savedAt,
                    const std::vector<ConceptRow>& concepts,
                    const std::vector<RelationRow>& relations,
                    const std::vector<RuleRow>& rules);
    bool load_state(std::string& stateText, std::string& neuralText) const;

    bool log_event(const std::string& kind, const std::string& detail,
                   std::int64_t atMs);

    bool has_web_document(const std::string& contentHash) const;
    bool record_web_document(const std::string& url, const std::string& title,
                             const std::string& contentHash, int learned,
                             std::int64_t fetchedAtMs);
    [[nodiscard]] std::vector<WebDocumentRow> web_documents(int limit = 20) const;

    [[nodiscard]] std::int64_t row_count(const std::string& table) const;

private:
    mutable SqliteDb db_;
    bool schemaReady_{false};
};

}  // namespace nexus::storage
