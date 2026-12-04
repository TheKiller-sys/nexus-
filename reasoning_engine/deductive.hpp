#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "core/types.hpp"
#include "infrastructure/config.hpp"

#include <optional>
#include <string>
#include <vector>

namespace nexus {

/// One step of an inference chain. Every conclusion is traceable back to the
/// premises and the rule that produced it.
struct Inference {
    enum class Mode {
        Deductive,
        Inductive,
        Abductive,
        Analogical,
        Causal,
        Probabilistic,
    };

    Mode mode{Mode::Deductive};
    std::string rule;                 ///< name of the rule applied
    std::vector<ConceptId> premises;
    ConceptId conclusion;
    RelationKind relation{RelationKind::Implies};
    double confidence{0.5};
    std::size_t depth{0};
    std::string explanation;

    [[nodiscard]] const char* mode_name() const noexcept;
};

/// A chain of inferences with an aggregate confidence.
struct ReasoningChain {
    std::vector<Inference> steps;
    ConceptId target;
    double confidence{0.0};
    bool valid{false};
    std::string summary;

    /// Aggregate confidence is the product of step confidences, softened so
    /// long chains do not collapse to zero.
    void recompute();
};

/// Deductive reasoning: is-a transitivity, implication chaining, modus ponens
/// over stored relations. Conclusions are certain *given* the premises, so
/// confidence is bounded by the weakest premise.
class DeductiveReasoner {
public:
    explicit DeductiveReasoner(AtomStore& store, Config config = default_config());

    /// Derives all concepts that `subject` is a kind of, up the is-a chain.
    [[nodiscard]] ReasoningChain classify(ConceptId subject, std::size_t maxDepth = 8) const;

    /// Checks whether `a` is-a `b` transitively.
    [[nodiscard]] std::optional<ReasoningChain> entails_is_a(ConceptId a, ConceptId b,
                                                             std::size_t maxDepth = 8) const;

    /// Follows a chain of Implies relations.
    [[nodiscard]] std::optional<ReasoningChain> modus_ponens(ConceptId premise,
                                                             std::size_t maxDepth = 8) const;

    /// Applies all deductive rules and materializes new relations in the store.
    /// Returns the inferences that were added.
    std::vector<Inference> materialize(std::size_t maxNew = 64);

private:
    AtomStore& store_;
    Config config_;
};

}  // namespace nexus
