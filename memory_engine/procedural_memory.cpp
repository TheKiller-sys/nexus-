#include "memory_engine/procedural_memory.hpp"

#include "infrastructure/clock.hpp"

#include <algorithm>
#include <unordered_set>

namespace nexus {

double Procedure::success_rate() const noexcept {
    const std::uint32_t total = successes + failures;
    if (total == 0) return 0.5;  // unknown, neutral prior
    return static_cast<double>(successes) / static_cast<double>(total);
}

ProcedureId ProceduralMemory::define(std::string name, std::vector<std::string> steps,
                                     std::vector<ConceptId> triggers) {
    Procedure p;
    p.id = ProcedureId(nextId_++);
    p.name = std::move(name);
    p.steps = std::move(steps);
    p.triggers = std::move(triggers);
    p.createdAtMs = now_ms();
    p.lastUsedMs = p.createdAtMs;

    const ProcedureId id = p.id;
    byName_[p.name] = id;
    procedures_[id.value()] = std::move(p);
    return id;
}

const Procedure* ProceduralMemory::get(ProcedureId id) const {
    auto it = procedures_.find(id.value());
    return it == procedures_.end() ? nullptr : &it->second;
}

const Procedure* ProceduralMemory::find_by_name(const std::string& name) const {
    auto it = byName_.find(name);
    if (it == byName_.end()) return nullptr;
    return get(it->second);
}

std::vector<const Procedure*> ProceduralMemory::applicable(
    const std::vector<ConceptId>& context, std::size_t limit) const {
    std::unordered_set<std::uint64_t> ctx;
    for (auto c : context) ctx.insert(c.value());

    std::vector<std::pair<double, const Procedure*>> scored;
    for (const auto& [id, p] : procedures_) {
        if (p.triggers.empty()) continue;
        std::size_t hits = 0;
        for (auto t : p.triggers) {
            if (ctx.count(t.value())) ++hits;
        }
        if (hits == 0) continue;
        const double coverage = static_cast<double>(hits) / static_cast<double>(p.triggers.size());
        scored.emplace_back(coverage * p.success_rate(), &p);
    }

    std::sort(scored.begin(), scored.end(),
              [](const auto& a, const auto& b) { return a.first > b.first; });

    std::vector<const Procedure*> out;
    for (std::size_t i = 0; i < scored.size() && out.size() < limit; ++i) {
        out.push_back(scored[i].second);
    }
    return out;
}

void ProceduralMemory::record_outcome(ProcedureId id, bool success) {
    auto it = procedures_.find(id.value());
    if (it == procedures_.end()) return;
    ++it->second.invocations;
    if (success) ++it->second.successes;
    else ++it->second.failures;
    it->second.lastUsedMs = now_ms();
}

bool ProceduralMemory::extend(ProcedureId id, std::string step) {
    auto it = procedures_.find(id.value());
    if (it == procedures_.end()) return false;
    it->second.steps.push_back(std::move(step));
    it->second.lastUsedMs = now_ms();
    return true;
}

std::vector<const Procedure*> ProceduralMemory::all() const {
    std::vector<const Procedure*> out;
    out.reserve(procedures_.size());
    for (const auto& [id, p] : procedures_) out.push_back(&p);
    return out;
}

void ProceduralMemory::restore(Procedure procedure) {
    // Keep the stored id and counters, and advance nextId_ past it so a later
    // define() cannot collide with a restored procedure.
    if (procedure.id.value() >= nextId_) nextId_ = procedure.id.value() + 1;
    const ProcedureId id = procedure.id;
    byName_[procedure.name] = id;
    procedures_[id.value()] = std::move(procedure);
}

}  // namespace nexus
