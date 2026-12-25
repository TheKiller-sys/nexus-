#pragma once

#include <atomic>
#include <cstdint>
#include <string>

namespace nexus {

/// Strongly typed identifier wrapper. Using a template keeps concept ids from
/// being confused with relation ids at compile time while still allowing
/// generic storage in maps.
template <typename Tag>
class Id {
public:
    Id() = default;
    explicit Id(std::uint64_t value) : value_(value) {}

    [[nodiscard]] std::uint64_t value() const noexcept { return value_; }
    [[nodiscard]] bool valid() const noexcept { return value_ != 0; }

    [[nodiscard]] std::string str() const { return std::to_string(value_); }

    friend bool operator==(const Id& a, const Id& b) noexcept { return a.value_ == b.value_; }
    friend bool operator!=(const Id& a, const Id& b) noexcept { return a.value_ != b.value_; }
    friend bool operator<(const Id& a, const Id& b) noexcept { return a.value_ < b.value_; }

private:
    std::uint64_t value_{0};
};

struct ConceptTag {};
struct RelationTag {};
struct HypothesisTag {};
struct EvidenceTag {};
struct EpisodeTag {};
struct ProcedureTag {};
struct TraceTag {};
struct RuleTag {};

using ConceptId = Id<ConceptTag>;
using RelationId = Id<RelationTag>;
using HypothesisId = Id<HypothesisTag>;
using EvidenceId = Id<EvidenceTag>;
using EpisodeId = Id<EpisodeTag>;
using ProcedureId = Id<ProcedureTag>;
using TraceId = Id<TraceTag>;
using RuleId = Id<RuleTag>;

/// Process-wide monotonically increasing id generator. Subsystems share it so
/// every atom in the system has a globally unique identity.
class IdGenerator {
public:
    static IdGenerator& instance();

    [[nodiscard]] std::uint64_t next();
    [[nodiscard]] std::uint64_t peek() const noexcept;

private:
    IdGenerator() = default;
    std::atomic<std::uint64_t> counter_{1};
};

template <typename Tag>
Id<Tag> next_id() {
    return Id<Tag>(IdGenerator::instance().next());
}

}  // namespace nexus
