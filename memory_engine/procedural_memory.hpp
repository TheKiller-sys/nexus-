#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "core/types.hpp"

#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace nexus {

/// A learned procedure: a named sequence of steps the system can replay.
struct Procedure {
    ProcedureId id;
    std::string name;
    std::vector<std::string> steps;
    std::vector<ConceptId> triggers;
    std::uint32_t invocations{0};
    std::uint32_t successes{0};
    std::uint32_t failures{0};
    std::int64_t createdAtMs{0};
    std::int64_t lastUsedMs{0};

    [[nodiscard]] double success_rate() const noexcept;
};

/// Procedural memory: how to do things. Stores reusable action sequences and
/// tracks their empirical success rate so the decision engine can prefer
/// procedures that actually work.
class ProceduralMemory {
public:
    ProcedureId define(std::string name, std::vector<std::string> steps,
                       std::vector<ConceptId> triggers = {});

    [[nodiscard]] const Procedure* get(ProcedureId id) const;
    [[nodiscard]] const Procedure* find_by_name(const std::string& name) const;

    /// Procedures whose triggers overlap the given concepts, ranked by
    /// success rate.
    [[nodiscard]] std::vector<const Procedure*> applicable(
        const std::vector<ConceptId>& context, std::size_t limit = 8) const;

    /// Records the outcome of one invocation.
    void record_outcome(ProcedureId id, bool success);

    /// Adds a step to an existing procedure (learning by extension).
    bool extend(ProcedureId id, std::string step);

    [[nodiscard]] std::size_t size() const noexcept { return procedures_.size(); }
    [[nodiscard]] std::vector<const Procedure*> all() const;

    /// Restores a procedure verbatim, preserving its id and its success
    /// counters. Used by persistence so reloading does not reset the empirical
    /// track record of every known procedure.
    void restore(Procedure procedure);

private:
    std::unordered_map<std::uint64_t, Procedure> procedures_;
    std::unordered_map<std::string, ProcedureId> byName_;
    std::uint64_t nextId_{1};
};

}  // namespace nexus
