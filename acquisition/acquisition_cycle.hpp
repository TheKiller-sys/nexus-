#pragma once

#include "acquisition/observation.hpp"
#include "acquisition/pattern_miner.hpp"
#include "concept_model/concept_object.hpp"
#include "concept_model/recognizer.hpp"
#include "concept_model/schema.hpp"

#include <optional>
#include <string>
#include <vector>

namespace nexus::acquisition {

/// Builds a candidate ConceptSchema from a discovered structural pattern.
///
/// The schema is CANDIDATE knowledge: it is returned as exploratory, never
/// certified. Schema building never invents constraints it did not observe.
class SchemaBuilder {
public:
    SchemaBuilder() = default;

    /// Builds a schema from a pattern. Returns nullopt when the pattern has no
    /// roles (nothing to build) or no contrast (nothing to distinguish it).
    [[nodiscard]] std::optional<concept_model::ConceptSchema> build(
        const StructuralPattern& pattern,
        const std::string& name) const;

    /// Builds a recognizer for the schema. The recognizer is provisional: it
    /// knows only what the pattern showed.
    [[nodiscard]] concept_model::Recognizer build_recognizer(
        const concept_model::ConceptSchema& schema) const;
};

/// Turns observations into a concept candidate. The full acquisition cycle.
///
/// This is the piece that makes Nexus able to produce concepts that were never
/// programmed. It does so by:
///  1. mining structural patterns (shape, not frequency)
///  2. building a candidate schema from the strongest pattern
///  3. synthesizing a recognizer
///  4. searching for negative cases that the recognizer would wrongly accept
///  5. recording the boundary it could establish
///
/// What it does NOT do: certify anything. Everything it produces is
/// exploratory and carries its provenance.
class AcquisitionCycle {
public:
    struct Config {
        MiningConfig mining;
        /// Minimum structural support for a pattern to become a concept
        /// candidate. Below this, the pattern is reported but not promoted to
        /// a concept, because too little of the data supports it.
        double min_structural_support{0.3};
        /// Maximum number of candidates to produce per run.
        std::size_t max_candidates{4};
    };

    struct Result {
        /// Candidate concepts, each exploratory.
        std::vector<concept_model::ConceptObject> candidates;

        /// Patterns that were mined but did not become candidates, with the
        /// reason. Kept so the caller can see what was rejected and why.
        struct Rejected {
            std::string shape_signature;
            std::string reason;
        };
        std::vector<Rejected> rejected;

        std::size_t observations_examined{0};
        std::size_t patterns_found{0};
    };

    AcquisitionCycle() = default;
    explicit AcquisitionCycle(Config config) : config_(config) {}

    [[nodiscard]] const Config& config() const noexcept { return config_; }
    void set_config(Config c) { config_ = c; }

    /// Runs the acquisition cycle over a set of observations.
    [[nodiscard]] Result run(const std::vector<Observation>& observations) const;

private:
    Config config_;
};

}  // namespace nexus::acquisition
