#include "memory_engine/memory_engine.hpp"

#include "infrastructure/log.hpp"

#include <algorithm>
#include <sstream>
#include <tuple>
#include <unordered_map>

namespace nexus {

const char* Recall::layer_name() const noexcept {
    switch (layer) {
        case Layer::Episodic: return "episodic";
        case Layer::Semantic: return "semantic";
        case Layer::Associative: return "associative";
        case Layer::Procedural: return "procedural";
        case Layer::Predictive: return "predictive";
    }
    return "unknown";
}

MemoryEngine::MemoryEngine(AtomStore& store, Config config)
    : store_(store),
      config_(std::move(config)),
      episodic_(static_cast<std::size_t>(config_.get_int("memory.episodic_capacity", 10000))),
      semantic_(store) {}

EpisodeId MemoryEngine::encode_experience(const std::string& summary,
                                          const std::vector<ConceptId>& concepts,
                                          TraceId trace, double salience) {
    const EpisodeId id = episodic_.record(summary, concepts, trace, salience);
    associative_.associate_set(concepts, 0.5);

    // Reinforce the concepts themselves: being mentioned is evidence they exist.
    for (auto c : concepts) {
        if (Concept* conceptPtr = store_.find(c)) {
            conceptPtr->confidence() = conceptPtr->confidence().revised_with(0.5, 0.0);
        }
    }
    log_debug("memory_engine", "episodio codificado: " + summary);
    return id;
}

std::vector<Recall> MemoryEngine::recall(const std::vector<ConceptId>& query,
                                         std::size_t limit) {
    std::vector<Recall> out;

    // 1. Episodic hits.
    for (const Episode* ep : episodic_.recall(query, limit)) {
        Recall r;
        r.layer = Recall::Layer::Episodic;
        r.episode = ep->id;
        r.score = ep->activation;
        r.description = ep->summary;
        if (!ep->concepts.empty()) r.conceptId = ep->concepts.front();
        out.push_back(std::move(r));
    }

    // 2. Semantic spread.
    for (const auto& hit : semantic_.spread_activation(query, 2, limit)) {
        Recall r;
        r.layer = Recall::Layer::Semantic;
        r.conceptId = hit.conceptId;
        r.score = hit.score;
        if (const Concept* c = store_.find(hit.conceptId)) {
            r.description = c->name() + " (" + hit.via + ")";
        }
        out.push_back(std::move(r));
    }

    // 3. Associative hits.
    for (auto seed : query) {
        for (const auto& [other, weight] : associative_.associates(seed, 4)) {
            Recall r;
            r.layer = Recall::Layer::Associative;
            r.conceptId = other;
            r.score = weight * 0.8;
            if (const Concept* c = store_.find(other)) {
                r.description = "asociado a " + c->name();
            }
            out.push_back(std::move(r));
        }
    }

    // 4. Applicable procedures.
    for (const Procedure* p : procedural_.applicable(query, 4)) {
        Recall r;
        r.layer = Recall::Layer::Procedural;
        r.procedure = p->id;
        r.score = p->success_rate();
        r.description = "procedimiento " + p->name;
        out.push_back(std::move(r));
    }

    std::sort(out.begin(), out.end(),
              [](const Recall& a, const Recall& b) { return a.score > b.score; });
    if (out.size() > limit) out.resize(limit);
    return out;
}

std::vector<Recall> MemoryEngine::recall_related(const std::vector<ConceptId>& query,
                                                 std::size_t maxDepth, std::size_t limit) {
    std::vector<Recall> out;
    for (const auto& hit : semantic_.spread_activation(query, maxDepth, limit)) {
        Recall r;
        r.layer = Recall::Layer::Semantic;
        r.conceptId = hit.conceptId;
        r.score = hit.score;
        r.description = "profundidad " + std::to_string(hit.depth) + " vía " + hit.via;
        if (const Concept* c = store_.find(hit.conceptId)) {
            r.description = c->name() + " — " + r.description;
        }
        out.push_back(std::move(r));
    }
    return out;
}

std::string MemoryEngine::reconstruct(EpisodeId id) const {
    const Episode* ep = episodic_.get(id);
    if (!ep) return {};

    std::string out = ep->summary;
    if (ep->concepts.empty()) return out;

    out += " | contexto: ";
    bool first = true;
    for (auto c : ep->concepts) {
        if (const Concept* conceptPtr = store_.find(c)) {
            if (!first) out += ", ";
            out += conceptPtr->name();
            first = false;
        }
    }

    // Add one hop of semantic context to reconstruct what surrounded the event.
    const auto related = semantic_.spread_activation(ep->concepts, 1, 4);
    if (!related.empty()) {
        out += " | relacionado: ";
        first = true;
        for (const auto& h : related) {
            if (const Concept* c = store_.find(h.conceptId)) {
                if (!first) out += ", ";
                out += c->name();
                first = false;
            }
        }
    }
    return out;
}

void MemoryEngine::consolidate() {
    const double threshold = config_.get_double("atoms.duplicate_threshold", 0.92);
    const std::size_t merged = semantic_.consolidate(threshold);
    associative_.decay(0.98);

    ++consolidationCounter_;
    const int interval = config_.get_int("evolution.consolidation_interval", 100);
    if (interval > 0 && consolidationCounter_ % static_cast<std::uint64_t>(interval) == 0) {
        const double halfLife = config_.get_double("memory.decay_half_life_hours", 168.0);
        const double forgetAt = config_.get_double("memory.forget_threshold", 0.08);
        const std::size_t dropped = episodic_.decay(halfLife, forgetAt);
        log_info("memory_engine", "consolidación: " + std::to_string(merged) + " fusiones, " +
                                      std::to_string(dropped) + " episodios olvidados");
    }
}

std::size_t MemoryEngine::forget() {
    const double halfLife = config_.get_double("memory.decay_half_life_hours", 168.0);
    const double forgetAt = config_.get_double("memory.forget_threshold", 0.08);
    const std::size_t dropped = episodic_.decay(halfLife, forgetAt);

    // Stale concepts: 30 days untouched with low confidence.
    const auto stale = semantic_.stale(30LL * 24 * 3600 * 1000, 0.2);
    for (auto id : stale) {
        store_.remove(id);
    }
    log_info("memory_engine", "olvido selectivo: " + std::to_string(dropped) +
                                  " episodios, " + std::to_string(stale.size()) + " conceptos");
    return dropped + stale.size();
}

std::vector<Contradiction> MemoryEngine::check_consistency() const {
    return store_.detect_contradictions();
}

std::uint64_t MemoryEngine::record_prediction(const std::string& statement,
                                              const std::vector<ConceptId>& context,
                                              double probability) {
    return predictive_.record(statement, context, probability);
}

bool MemoryEngine::resolve_prediction(std::uint64_t id, bool actual) {
    return predictive_.resolve(id, actual);
}

std::string MemoryEngine::serialize() const {
    std::ostringstream out;
    out << "NEXUS_MEMORY_V1\n";
    out << "episodes " << episodic_.size() << "\n";
    for (const Episode* ep : episodic_.recent(episodic_.size())) {
        out << "E " << ep->id.str() << " " << ep->timestampMs << " " << ep->salience << " "
            << ep->activation << " " << ep->recalls << " ";
        for (std::size_t i = 0; i < ep->concepts.size(); ++i) {
            if (i) out << ",";
            out << ep->concepts[i].value();
        }
        out << " " << ep->summary << "\n";
    }
    return out.str();
}

void MemoryEngine::deserialize(const std::string& data) {
    std::istringstream in(data);
    std::string line;
    std::getline(in, line);  // header
    if (line != "NEXUS_MEMORY_V1") {
        log_warn("memory_engine", "formato de memoria desconocido, se ignora");
        return;
    }
    while (std::getline(in, line)) {
        if (line.rfind("episodes ", 0) == 0) continue;
        if (line.rfind("E ", 0) != 0) continue;
        std::istringstream ls(line.substr(2));
        std::string idStr;
        std::int64_t ts = 0;
        double salience = 0.5;
        double activation = 0.5;
        std::uint32_t recalls = 0;
        std::string conceptsCsv;
        ls >> idStr >> ts >> salience >> activation >> recalls >> conceptsCsv;

        std::vector<ConceptId> concepts;
        std::istringstream cs(conceptsCsv);
        std::string item;
        while (std::getline(cs, item, ',')) {
            if (item.empty()) continue;
            concepts.push_back(ConceptId(std::stoull(item)));
        }
        std::string summary;
        std::getline(ls, summary);
        if (!summary.empty() && summary.front() == ' ') summary.erase(0, 1);

        episodic_.record(summary, concepts, TraceId{}, salience);
    }
}

}  // namespace nexus
