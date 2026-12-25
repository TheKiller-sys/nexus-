#include "memory_engine/predictive_memory.hpp"

#include "infrastructure/clock.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace nexus {

std::uint64_t PredictiveMemory::record(std::string statement, std::vector<ConceptId> context,
                                       double probability) {
    PredictionRecord r;
    r.id = nextId_++;
    r.statement = std::move(statement);
    r.context = std::move(context);
    r.predictedProbability = std::clamp(probability, 0.0, 1.0);
    r.createdAtMs = now_ms();

    const std::uint64_t id = r.id;
    records_.push_back(std::move(r));
    while (records_.size() > kCapacity) records_.pop_front();
    return id;
}

bool PredictiveMemory::resolve(std::uint64_t id, bool actual) {
    for (auto& r : records_) {
        if (r.id != id) continue;
        r.actualOutcome = actual;
        r.resolvedAtMs = now_ms();
        const double truth = actual ? 1.0 : 0.0;
        r.error = std::abs(r.predictedProbability - truth);
        return true;
    }
    return false;
}

double PredictiveMemory::calibration_error() const {
    double sum = 0.0;
    std::size_t n = 0;
    for (const auto& r : records_) {
        if (!r.actualOutcome.has_value()) continue;
        sum += r.error;
        ++n;
    }
    return n == 0 ? 0.0 : sum / static_cast<double>(n);
}

double PredictiveMemory::accuracy(double tolerance) const {
    std::size_t total = 0;
    std::size_t good = 0;
    for (const auto& r : records_) {
        if (!r.actualOutcome.has_value()) continue;
        ++total;
        if (r.error <= tolerance) ++good;
    }
    return total == 0 ? 0.5 : static_cast<double>(good) / static_cast<double>(total);
}

double PredictiveMemory::accuracy_for(const std::vector<ConceptId>& context,
                                      double tolerance) const {
    std::unordered_set<std::uint64_t> ctx;
    for (auto c : context) ctx.insert(c.value());

    std::size_t total = 0;
    std::size_t good = 0;
    for (const auto& r : records_) {
        if (!r.actualOutcome.has_value()) continue;
        bool overlap = false;
        for (auto c : r.context) {
            if (ctx.count(c.value())) {
                overlap = true;
                break;
            }
        }
        if (!overlap) continue;
        ++total;
        if (r.error <= tolerance) ++good;
    }
    return total == 0 ? 0.5 : static_cast<double>(good) / static_cast<double>(total);
}

std::vector<PredictionRecord> PredictiveMemory::recent(std::size_t limit) const {
    std::vector<PredictionRecord> out;
    for (auto it = records_.rbegin(); it != records_.rend() && out.size() < limit; ++it) {
        out.push_back(*it);
    }
    return out;
}

std::size_t PredictiveMemory::resolved_count() const {
    std::size_t n = 0;
    for (const auto& r : records_) {
        if (r.actualOutcome.has_value()) ++n;
    }
    return n;
}

void PredictiveMemory::restore(PredictionRecord record) {
    // Keep the stored id and advance nextId_ past it so a later record() does
    // not reuse an id that already belongs to a restored prediction.
    if (record.id >= nextId_) nextId_ = record.id + 1;
    records_.push_back(std::move(record));
    while (records_.size() > kCapacity) records_.pop_front();
}

}  // namespace nexus
