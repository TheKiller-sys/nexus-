#pragma once

#include "acquisition/observation.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace nexus::acquisition {

/// Parameters that control mining. Deliberately explicit: a pattern miner with
/// hidden thresholds is a pattern miner whose results cannot be reproduced.
struct MiningConfig {
    /// Minimum number of observations that must exhibit a shape for it to be
    /// reported. 2 is the floor that makes a shape "recurring" rather than
    /// "observed once".
    std::size_t min_support{2};

    /// Maximum number of roles a discovered pattern may have. Prevents the
    /// miner from reporting the entire observation graph as one "pattern".
    std::size_t max_roles{8};

    /// When true, observations that exhibit the shape with exactly one element
    /// missing are recorded as near-misses. Near-misses are what make contrast
    /// possible; without them a pattern is untested.
    bool collect_near_misses{true};
};

/// Finds structural patterns across observations.
///
/// What this does and does NOT do:
///  - It DOES identify recurring shapes: same role configuration, same typed
///    relations between roles, independent of the concrete concept ids.
///  - It DOES record near-misses (observations that almost fit).
///  - It does NOT count co-occurrence frequencies and call it structure.
///    Support is reported, but the pattern is defined by SHAPE, not by how
///    often a pair of nodes appears together.
///
/// The distinction matters: "X and Y appear together 50 times" is a frequency.
/// "Every observation has a node connected to another node by is_a, and the
/// two are always distinct" is a structure.
class PatternMiner {
public:
    PatternMiner() = default;
    explicit PatternMiner(MiningConfig config) : config_(config) {}

    [[nodiscard]] const MiningConfig& config() const noexcept { return config_; }
    void set_config(MiningConfig c) { config_ = c; }

    /// Mines patterns from a set of observations. Deterministic: same input,
    /// same output, same order.
    [[nodiscard]] std::vector<StructuralPattern> mine(
        const std::vector<Observation>& observations) const;

private:
    MiningConfig config_;
};

}  // namespace nexus::acquisition
