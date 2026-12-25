// Nexus cognitive benchmark harness — in-process, deterministic, no CLI.
//
// Why this exists: the CLI spawns a fresh process per invocation, so any
// measurement taken through it includes process startup and (critically) loses
// all in-memory state between calls. That makes CLI-based numbers meaningless
// for cognition. This harness instantiates Nexus directly so that a single
// process can teach, query and measure the same live graph.
//
// It is NOT a test. Tests assert behaviour; this measures it and writes JSON.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace nexus::bench {

/// Deterministic PRNG (splitmix64). The benchmarks must be reproducible: same
/// seed -> same corpus -> same numbers. std::mt19937 distributions vary across
/// standard library implementations, so we do not use them.
class Rng {
public:
    explicit Rng(std::uint64_t seed) : state_(seed) {}

    std::uint64_t next() {
        std::uint64_t z = (state_ += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }

    /// Uniform in [0, n). n must be > 0.
    std::size_t below(std::size_t n) { return static_cast<std::size_t>(next() % n); }

    /// Fisher-Yates shuffle over a vector of strings.
    void shuffle(std::vector<std::string>& v) {
        for (std::size_t i = v.size(); i > 1; --i) {
            std::size_t j = below(i);
            std::swap(v[i - 1], v[j]);
        }
    }

private:
    std::uint64_t state_;
};

/// Outcome of a single recognition attempt. Three-valued on purpose: a boolean
/// cannot express abstention, and abstention is the whole point of the
/// Recognizer contract (see plan §"Kernel y confianza").
enum class Outcome {
    TruePositive,   ///< said yes, and it was an instance
    TrueNegative,   ///< said no, and it was not an instance
    FalsePositive,  ///< said yes, and it was not an instance
    FalseNegative,  ///< said no, and it was an instance
    Abstained,      ///< declined to decide
};

/// Aggregate recognition metrics. Precision and recall are computed over
/// decided cases only; abstention is reported separately because a system that
/// abstains on everything has perfect precision and zero usefulness.
struct RecognitionMetrics {
    std::size_t truePositives{0};
    std::size_t trueNegatives{0};
    std::size_t falsePositives{0};
    std::size_t falseNegatives{0};
    std::size_t abstained{0};

    [[nodiscard]] std::size_t decided() const {
        return truePositives + trueNegatives + falsePositives + falseNegatives;
    }
    [[nodiscard]] std::size_t total() const { return decided() + abstained; }

    [[nodiscard]] double precision() const {
        const std::size_t denom = truePositives + falsePositives;
        return denom ? static_cast<double>(truePositives) / static_cast<double>(denom) : 0.0;
    }
    [[nodiscard]] double recall() const {
        const std::size_t denom = truePositives + falseNegatives;
        return denom ? static_cast<double>(truePositives) / static_cast<double>(denom) : 0.0;
    }
    [[nodiscard]] double abstentionRate() const {
        const std::size_t denom = total();
        return denom ? static_cast<double>(abstained) / static_cast<double>(denom) : 0.0;
    }
    [[nodiscard]] double falsePositiveRate() const {
        const std::size_t denom = trueNegatives + falsePositives;
        return denom ? static_cast<double>(falsePositives) / static_cast<double>(denom) : 0.0;
    }
    [[nodiscard]] double falseNegativeRate() const {
        const std::size_t denom = truePositives + falseNegatives;
        return denom ? static_cast<double>(falseNegatives) / static_cast<double>(denom) : 0.0;
    }
};

void record(RecognitionMetrics& m, Outcome o);

/// Wall-clock and memory probe for a single measured operation.
struct Timing {
    std::int64_t elapsedMs{0};
    std::size_t conceptsBefore{0};
    std::size_t conceptsAfter{0};
    std::size_t relationsBefore{0};
    std::size_t relationsAfter{0};
};

/// Writes a JSON report to `path`. Returns false if the file could not be
/// opened. The JSON is intentionally flat and stable so it can be diffed
/// across runs.
bool write_report(const std::string& path, const std::string& json);

/// Escapes a string for embedding in JSON.
std::string json_escape(const std::string& s);

/// Formats a double with fixed precision for stable JSON output.
std::string json_number(double v, int decimals = 6);

}  // namespace nexus::bench
