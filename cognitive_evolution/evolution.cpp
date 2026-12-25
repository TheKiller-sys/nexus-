#include "cognitive_evolution/evolution.hpp"

#include "infrastructure/clock.hpp"
#include "infrastructure/log.hpp"

#include <algorithm>
#include <cmath>

namespace nexus {

double StrategyPreference::success_rate() const noexcept {
    if (uses == 0) return 0.5;
    return static_cast<double>(successes) / static_cast<double>(uses);
}

CognitiveEvolution::CognitiveEvolution(AtomStore& store, MemoryEngine& memory, Config config)
    : store_(store), memory_(memory), config_(std::move(config)) {
    baselineConfidence_ = average_confidence();
}

double CognitiveEvolution::average_confidence() const {
    if (store_.concept_count() == 0) return 0.0;
    double sum = 0.0;
    store_.for_each_concept([&](const Concept& c) { sum += c.confidence().value; });
    return sum / static_cast<double>(store_.concept_count());
}

void CognitiveEvolution::record(std::string description, std::vector<ConceptId> affected,
                                double before, double after, std::string kind) {
    EvolutionRecord r;
    r.id = nextRecordId_++;
    r.description = std::move(description);
    r.affected = std::move(affected);
    r.confidenceBefore = before;
    r.confidenceAfter = after;
    r.timestampMs = now_ms();
    r.kind = std::move(kind);
    history_.push_back(std::move(r));

    // Cap history so long sessions do not grow without bound.
    if (history_.size() > 5000) {
        history_.erase(history_.begin(), history_.begin() + 1000);
    }
}

void CognitiveEvolution::acquire(const std::vector<ConceptId>& concepts, double confidence,
                                 const std::string& source) {
    double before = 0.0;
    std::size_t n = 0;
    for (auto id : concepts) {
        Concept* c = store_.find(id);
        if (!c) continue;
        before += c->confidence().value;
        ++n;
        // Acquisition is weak evidence, but it must never lower an already
        // higher belief: one mention reinforces, it does not punish.
        const Confidence revised = c->confidence().revised_with(confidence, 0.0);
        if (revised.value > c->confidence().value) {
            c->confidence() = revised;
        } else {
            // Keep the value but accumulate the evidence mass so the belief is
            // recorded as better supported even when the ratio cannot rise.
            c->confidence().mass += confidence;
            c->confidence().value =
                std::min(1.0, c->confidence().value + confidence * 0.02);
        }
    }
    const double avgBefore = n ? before / static_cast<double>(n) : 0.0;
    record("adquisición desde " + source, concepts, avgBefore, confidence, "acquire");
    log_debug("evolution", "adquirido conocimiento desde " + source);
}

void CognitiveEvolution::revise(ConceptId conceptRef, bool predictionWasCorrect,
                                double observedConfidence) {
    Concept* c = store_.find(conceptRef);
    if (!c) return;

    const double before = c->confidence().value;
    if (predictionWasCorrect) {
        c->confidence() = c->confidence().revised_with(observedConfidence, 0.0);
    } else {
        // Failure is stronger evidence than success: negative evidence gets
        // double weight, which is the standard asymmetry in belief revision.
        c->confidence() = c->confidence().revised_with(0.0, observedConfidence * 2.0);
    }

    ++revisions_;
    record(predictionWasCorrect ? "refuerzo por acierto" : "revisión por error", {conceptRef},
           before, c->confidence().value, "revise");
    log_info("evolution", std::string(predictionWasCorrect ? "refuerzo" : "revisión") +
                              " de " + c->name());
}

void CognitiveEvolution::consolidate() {
    const double before = average_confidence();
    memory_.consolidate();
    const double after = average_confidence();
    record("consolidación de memoria", {}, before, after, "consolidate");
}

bool CognitiveEvolution::degrading() const {
    const double guard = config_.get_double("evolution.degradation_guard", 0.2);
    const double current = average_confidence();

    // Degradation signal 1: average confidence dropped sharply.
    if (baselineConfidence_ > 0.0 && current < baselineConfidence_ * (1.0 - guard)) {
        log_warn("evolution", "posible degradación: confianza media " +
                                  std::to_string(current) + " vs base " +
                                  std::to_string(baselineConfidence_));
        return true;
    }

    // Degradation signal 2: contradictions piling up.
    const auto contradictions = store_.detect_contradictions();
    if (contradictions.size() > 50) {
        log_warn("evolution", "posible degradación: " +
                                  std::to_string(contradictions.size()) + " contradicciones");
        return true;
    }

    return false;
}

void CognitiveEvolution::record_strategy(const std::string& problemShape, Inference::Mode mode,
                                         bool success) {
    for (auto& s : strategies_) {
        if (s.problemShape != problemShape || s.mode != mode) continue;
        ++s.uses;
        if (success) ++s.successes;
        return;
    }
    StrategyPreference s;
    s.problemShape = problemShape;
    s.mode = mode;
    s.uses = 1;
    s.successes = success ? 1 : 0;
    strategies_.push_back(std::move(s));
}

Inference::Mode CognitiveEvolution::best_strategy(const std::string& problemShape) const {
    const StrategyPreference* best = nullptr;
    for (const auto& s : strategies_) {
        if (s.problemShape != problemShape) continue;
        if (!best || s.success_rate() > best->success_rate()) best = &s;
    }
    // Default heuristic when nothing has been learned yet.
    if (!best) {
        if (problemShape == "causal") return Inference::Mode::Causal;
        if (problemShape == "classification") return Inference::Mode::Deductive;
        if (problemShape == "explanation") return Inference::Mode::Abductive;
        if (problemShape == "novel") return Inference::Mode::Analogical;
        return Inference::Mode::Deductive;
    }
    return best->mode;
}

void CognitiveEvolution::evolve() {
    if (degrading()) {
        // Recovery: drop the least supported concepts.
        const auto stale = memory_.semantic().stale(7LL * 24 * 3600 * 1000, 0.15);
        for (auto id : stale) {
            store_.remove(id);
        }
        if (!stale.empty()) {
            record("poda de recuperación: " + std::to_string(stale.size()) + " conceptos", stale,
                   0.0, 0.0, "prune");
        }
        baselineConfidence_ = average_confidence();
    }

    consolidate();
}

std::optional<CognitiveEvolution::ContradictionNote> CognitiveEvolution::check_conflict(
    ConceptId subject, ConceptId object) const {
    const Concept* subj = store_.find(subject);
    if (!subj) return std::nullopt;

    // Look at what the subject already IS. A conflict is the same subject
    // asserted to be two different things at once.
    for (auto rid : store_.out_edges(subject, RelationKind::IsA)) {
        const Relation* r = store_.find(rid);
        if (!r) continue;
        if (r->to() == object) return std::nullopt;  // same claim: no conflict
        if (r->confidence().value < 0.5) continue;   // weak belief: not a conflict yet

        ContradictionNote note;
        note.subject = subject;
        note.previous = r->to();
        note.incoming = object;
        const Concept* prev = store_.find(note.previous);
        const Concept* inc = store_.find(object);
        note.description = subj->name() + " ya era " + (prev ? prev->name() : "?") +
                           " y ahora se afirma " + (inc ? inc->name() : "?");
        return note;
    }
    return std::nullopt;
}

void CognitiveEvolution::resolve_conflict(const ContradictionNote& note) {
    // Resolution rule: the more recently asserted belief wins, but the old one
    // is not erased — it is demoted so the contradiction stays auditable.
    for (auto rid : store_.out_edges(note.subject, RelationKind::IsA)) {
        Relation* r = store_.find(rid);
        if (!r) continue;
        if (r->to() != note.previous) continue;
        r->confidence().value = std::min(r->confidence().value, 0.35);
        r->confidence().mass += 1.0;
    }

    ContradictionNote applied = note;
    applied.resolution = "kept_incoming";
    conflicts_.push_back(std::move(applied));

    const Concept* subj = store_.find(note.subject);
    record("contradicción resuelta: " + (subj ? subj->name() : "?") + " -> " +
               std::to_string(note.incoming.value()),
           {note.subject, note.previous, note.incoming}, 0.0, 0.0, "adapt");
    log_info("evolution", "contradicción resuelta: " + note.description);
}

void CognitiveEvolution::record_correction(const std::string& input, const std::string& wrong,
                                           const std::string& correct, const std::string& kind) {
    Correction c;
    c.input = input;
    c.wrong = wrong;
    c.correct = correct;
    c.kind = kind;
    c.timestampMs = now_ms();
    corrections_.push_back(std::move(c));

    record("corrección de usuario: " + wrong + " -> " + correct, {}, 0.0, 0.0, "correction");
    log_info("evolution", "corrección registrada (" + kind + "): " + wrong + " -> " + correct);
}

CognitiveEvolution::Snapshot CognitiveEvolution::snapshot() const {
    Snapshot s;
    s.history = history_;
    s.strategies = strategies_;
    s.corrections = corrections_;
    s.conflicts = conflicts_;
    s.nextRecordId = nextRecordId_;
    s.revisions = revisions_;
    s.baselineConfidence = baselineConfidence_;
    return s;
}

void CognitiveEvolution::restore(Snapshot s) {
    history_ = std::move(s.history);
    strategies_ = std::move(s.strategies);
    corrections_ = std::move(s.corrections);
    conflicts_ = std::move(s.conflicts);
    revisions_ = s.revisions;
    baselineConfidence_ = s.baselineConfidence;

    // Never let a restored nextRecordId collide with an existing record.
    std::uint64_t maxId = 0;
    for (const auto& r : history_) maxId = std::max(maxId, r.id);
    nextRecordId_ = std::max(s.nextRecordId, maxId + 1);
}

}  // namespace nexus
