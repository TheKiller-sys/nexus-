#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "cognitive_synthesis/synthesis.hpp"
#include "core/types.hpp"
#include "infrastructure/config.hpp"
#include "self_organizing_cognition/problem_shape.hpp"

#include <string>
#include <vector>

namespace nexus {

/// A cognitive route: the ordered set of engines to activate for a problem.
struct CognitiveRoute {
    ProblemShape shape{ProblemShape::Unknown};
    std::vector<Inference::Mode> modes;
    bool useIntuitive{true};
    bool useAnalytical{true};
    bool useDiscovery{false};
    bool usePrediction{false};
    std::int64_t budgetMs{5000};
    std::string rationale;
};

/// Self-organizing cognition: decides *how* to think about a problem instead of
/// always running the same pipeline. This is the meta-cognitive layer.
class SelfOrganizingCognition {
public:
    SelfOrganizingCognition(AtomStore& store, CognitiveSynthesis& synthesis,
                            Config config = default_config());

    /// Classifies the problem from its seed concepts and surface text.
    [[nodiscard]] ProblemShape classify(const std::vector<ConceptId>& seeds,
                                        const std::string& text = "") const;

    /// Builds the cognitive route for a problem shape.
    [[nodiscard]] CognitiveRoute plan(ProblemShape shape) const;

    /// Runs the full adaptive cycle: classify -> plan -> think -> adapt.
    [[nodiscard]] Thought solve(const std::vector<ConceptId>& seeds, const std::string& text,
                                ExecutionContext& ctx);

    /// Reorganizes after a failed cycle: widens the route and retries once.
    [[nodiscard]] Thought reorganize(const CognitiveRoute& failed, const Thought& previous,
                                     ExecutionContext& ctx);

    /// Efficiency report: how much each problem shape costs on average.
    [[nodiscard]] std::string efficiency_report() const;

    /// Records the cost of one cycle for the efficiency report.
    void record_cycle(ProblemShape shape, std::int64_t elapsedMs, bool success);

    /// Serializable snapshot of the meta-cognitive statistics.
    struct Snapshot {
        std::vector<std::pair<ProblemShape, std::pair<std::uint32_t, std::pair<std::uint32_t, std::int64_t>>>> stats;
    };

    [[nodiscard]] Snapshot snapshot() const;
    void restore(Snapshot s);

private:
    struct CycleStat {
        std::uint32_t count{0};
        std::uint32_t successes{0};
        std::int64_t totalMs{0};
    };

    AtomStore& store_;
    CognitiveSynthesis& synthesis_;
    Config config_;
    std::vector<std::pair<ProblemShape, CycleStat>> stats_;
};

}  // namespace nexus
