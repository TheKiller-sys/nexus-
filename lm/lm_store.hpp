#pragma once

#include "storage/sqlite_db.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace nexus::lm {

/// Row shape for a stored language model.
struct LmRecord {
    std::int64_t id{0};
    std::string createdAt;
    std::size_t vocab{0};
    std::size_t parameters{0};
    std::uint64_t tokensSeen{0};
    double perplexity{0.0};
    std::string note;
    std::string blob;
};

/// Persists trained language models in the same SQLite database the rest of
/// NEXUS writes to.
///
/// The blob is the exact `LanguageModel::serialize()` output (weights, optimizer
/// state, vocabulary), so a restore is bit-identical. Every save appends a row:
/// the previous model stays there as history instead of being overwritten.
class LmStore {
public:
    bool open(const std::string& path);
    void close() { db_.close(); }
    [[nodiscard]] bool is_open() const noexcept { return db_.is_open(); }
    [[nodiscard]] const std::string& error() const noexcept { return db_.error(); }

    bool ensure_schema();

    /// Appends a model. Returns the row id, or 0 on failure.
    std::int64_t save(const std::string& blob, std::size_t vocab, std::size_t parameters,
                      std::uint64_t tokensSeen, double perplexity, const std::string& note);

    /// Most recently stored model, or nullopt when the table is empty.
    [[nodiscard]] std::optional<LmRecord> latest() const;

    /// Most recent model that actually has weights.
    [[nodiscard]] std::optional<LmRecord> by_id(std::int64_t id) const;

    [[nodiscard]] std::int64_t count() const;

private:
    mutable storage::SqliteDb db_;
    bool schemaReady_{false};
};

}  // namespace nexus::lm
