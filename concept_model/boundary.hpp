#pragma once

#include "concept_model/schema.hpp"
#include "core/types.hpp"
#include "infrastructure/ids.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace nexus::concept_model {

/// How a boundary item relates to the concept's validity.
enum class BoundaryKind {
    Exception,       ///< a known case where the concept does not apply
    Counterexample,  ///< an instance that was thought to be a member and is not
    LimitCondition,  ///< a stated condition outside which validity is unknown
    UnknownRegion,   ///< explicitly acknowledged ignorance, not a claim
};

[[nodiscard]] const char* to_string(BoundaryKind k) noexcept;

/// One boundary item. Carries its own provenance: a counterexample found by
/// search is weaker evidence than one observed directly.
struct BoundaryItem {
    BoundaryKind kind{BoundaryKind::Exception};
    std::string description;
    std::vector<ConceptId> instances;   ///< concrete instances exhibiting the boundary
    Provenance provenance;
    double severity{0.5};               ///< how damaging to the concept's validity
    std::int64_t recordedAtMs{0};
};

/// Boundary (B). Records where a concept stops working.
///
/// Critical invariant: an empty boundary is NOT evidence of universal validity.
/// The type makes that explicit via `has_been_searched` and `search_exhausted`.
/// A concept that was never searched for counterexamples must not be treated
/// as if it had survived a search.
class Boundary {
public:
    Boundary() = default;

    void add(BoundaryItem item);
    [[nodiscard]] const std::vector<BoundaryItem>& items() const noexcept { return items_; }
    [[nodiscard]] std::size_t size() const noexcept { return items_.size(); }
    [[nodiscard]] bool empty() const noexcept { return items_.empty(); }

    [[nodiscard]] std::vector<BoundaryItem> of_kind(BoundaryKind kind) const;
    [[nodiscard]] std::size_t counterexample_count() const;

    /// Declares the domain in which the concept is claimed to apply. An empty
    /// domain means "unrestricted", which is a claim in itself.
    void set_domain(std::string domain_description);
    [[nodiscard]] const std::string& domain() const noexcept { return domain_; }

    /// Records that a counterexample search was performed and how it went.
    void record_search(bool exhausted, std::size_t candidates_examined);
    [[nodiscard]] bool has_been_searched() const noexcept { return has_been_searched_; }
    [[nodiscard]] bool search_exhausted() const noexcept { return search_exhausted_; }
    [[nodiscard]] std::size_t candidates_examined() const noexcept {
        return candidates_examined_;
    }

    /// True only when a search was actually run to exhaustion and found nothing.
    /// This is the ONLY condition under which "no known counterexamples" may be
    /// read as supportive. Even then it is not a proof.
    [[nodiscard]] bool searched_and_clean() const noexcept {
        return has_been_searched_ && search_exhausted_ && counterexample_count() == 0;
    }

    /// True when the concept is known to be refuted (any counterexample).
    [[nodiscard]] bool refuted() const noexcept { return counterexample_count() > 0; }

    [[nodiscard]] std::string to_string() const;
    [[nodiscard]] static std::optional<Boundary> from_string(const std::string& s);

private:
    std::vector<BoundaryItem> items_;
    std::string domain_;
    bool has_been_searched_{false};
    bool search_exhausted_{false};
    std::size_t candidates_examined_{0};
};

}  // namespace nexus::concept_model
