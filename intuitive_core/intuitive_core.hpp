#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "infrastructure/config.hpp"
#include "memory_engine/associative_memory.hpp"
#include "memory_engine/semantic_memory.hpp"

#include <string>
#include <vector>

namespace nexus {

/// A fast, pre-verbal hunch. Not a conclusion: a candidate worth examining.
struct Intuition {
    enum class Kind {
        Association,   ///< "these two things feel related"
        Recognition,   ///< "this looks like something I have seen"
        Analogy,       ///< "this is shaped like that"
        Possibility,   ///< "this could be"
    };

    Kind kind{Kind::Association};
    std::vector<ConceptId> concepts;
    double strength{0.0};
    double confidence{0.0};
    std::string hint;

    [[nodiscard]] const char* kind_name() const noexcept;
};

/// The intuitive core. Deliberately fast and cheap: no deep search, no
/// verification. It produces candidates in O(degree) and hands them to the
/// analytical core for scrutiny. This is the System-1 half of the architecture.
class IntuitiveCore {
public:
    IntuitiveCore(AtomStore& store, AssociativeMemory& associative, SemanticMemory& semantic,
                  Config config = default_config());

    /// Pattern recognition: which known concepts does this input resemble?
    [[nodiscard]] std::vector<Intuition> recognize(const std::vector<ConceptId>& input,
                                                   std::size_t limit = 6) const;

    /// Fast association: what comes to mind when thinking about these concepts?
    [[nodiscard]] std::vector<Intuition> associate(const std::vector<ConceptId>& input,
                                                   std::size_t limit = 8) const;

    /// Structural transfer: what knowledge from a similar domain applies here?
    [[nodiscard]] std::vector<Intuition> transfer(const std::vector<ConceptId>& input,
                                                  std::size_t limit = 5) const;

    /// Generates possibilities without judging them yet.
    [[nodiscard]] std::vector<Intuition> generate_possibilities(
        const std::vector<ConceptId>& input, std::size_t limit = 8) const;

    /// Full intuitive pass: recognition + association + possibility generation.
    [[nodiscard]] std::vector<Intuition> think(const std::vector<ConceptId>& input,
                                               std::size_t limit = 10) const;

private:
    AtomStore& store_;
    AssociativeMemory& associative_;
    SemanticMemory& semantic_;
    Config config_;
};

}  // namespace nexus
