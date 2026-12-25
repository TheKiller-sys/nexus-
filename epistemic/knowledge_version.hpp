#pragma once

#include "infrastructure/ids.hpp"

#include <cstdint>
#include <string>

namespace nexus::epistemic {

/// Identity of a knowledge object across revisions. Stable: never changes when
/// the object is revised. The pair (lineage, revision) addresses a concrete,
/// immutable snapshot of the object.
struct KnowledgeLineage {
    std::uint64_t value{0};

    [[nodiscard]] bool valid() const noexcept { return value != 0; }
    [[nodiscard]] std::string str() const { return std::to_string(value); }

    friend bool operator==(const KnowledgeLineage& a, const KnowledgeLineage& b) noexcept {
        return a.value == b.value;
    }
    friend bool operator!=(const KnowledgeLineage& a, const KnowledgeLineage& b) noexcept {
        return a.value != b.value;
    }
    friend bool operator<(const KnowledgeLineage& a, const KnowledgeLineage& b) noexcept {
        return a.value < b.value;
    }
};

/// Monotonically increasing revision counter inside a lineage. Revision 0 is
/// the original creation. Every revision produces a NEW version; nothing is
/// ever mutated in place.
struct KnowledgeVersion {
    KnowledgeLineage lineage;
    std::uint32_t revision{0};

    [[nodiscard]] bool valid() const noexcept { return lineage.valid(); }
    [[nodiscard]] std::string str() const {
        return lineage.str() + "@" + std::to_string(revision);
    }

    friend bool operator==(const KnowledgeVersion& a, const KnowledgeVersion& b) noexcept {
        return a.lineage == b.lineage && a.revision == b.revision;
    }
    friend bool operator!=(const KnowledgeVersion& a, const KnowledgeVersion& b) noexcept {
        return !(a == b);
    }
    friend bool operator<(const KnowledgeVersion& a, const KnowledgeVersion& b) noexcept {
        if (a.lineage != b.lineage) return a.lineage < b.lineage;
        return a.revision < b.revision;
    }
};

/// Allocates new lineages. Kept separate from the global IdGenerator so that
/// epistemic identity can be reasoned about independently (and so tests can
/// reset it without touching atom ids).
class LineageAllocator {
public:
    static LineageAllocator& instance();

    [[nodiscard]] KnowledgeLineage next();
    [[nodiscard]] std::uint64_t peek() const noexcept { return counter_; }

private:
    LineageAllocator() = default;
    std::uint64_t counter_{1};
};

[[nodiscard]] KnowledgeLineage new_lineage();

}  // namespace nexus::epistemic
