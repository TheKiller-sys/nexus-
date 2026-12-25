#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "core/types.hpp"
#include "infrastructure/config.hpp"
#include "memory_engine/associative_memory.hpp"
#include "memory_engine/episodic_memory.hpp"
#include "memory_engine/predictive_memory.hpp"
#include "memory_engine/procedural_memory.hpp"
#include "memory_engine/semantic_memory.hpp"

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace nexus {

/// A unified memory result: what was recalled and from which subsystem.
struct Recall {
    enum class Layer { Episodic, Semantic, Associative, Procedural, Predictive };

    Layer layer{Layer::Semantic};
    ConceptId conceptId;
    EpisodeId episode;
    ProcedureId procedure;
    double score{0.0};
    std::string description;

    [[nodiscard]] const char* layer_name() const noexcept;
};

/// Facade over the five memory subsystems. Engines talk to this instead of
/// touching individual stores, which keeps retrieval policy in one place.
class MemoryEngine {
public:
    MemoryEngine(AtomStore& store, Config config = default_config());

    /// Encodes an experience: writes an episode, reinforces associations and
    /// updates semantic knowledge in one call.
    EpisodeId encode_experience(const std::string& summary,
                                const std::vector<ConceptId>& concepts,
                                TraceId trace, double salience = 0.5);

    /// Contextual retrieval: combines episodic, semantic and associative hits.
    [[nodiscard]] std::vector<Recall> recall(const std::vector<ConceptId>& query,
                                             std::size_t limit = 12);

    /// Relational retrieval: follows graph paths from the query concepts.
    [[nodiscard]] std::vector<Recall> recall_related(const std::vector<ConceptId>& query,
                                                     std::size_t maxDepth = 2,
                                                     std::size_t limit = 12);

    /// Reconstructs a memory by combining an episode with semantic context.
    [[nodiscard]] std::string reconstruct(EpisodeId id) const;

    /// Consolidation cycle: dedupe concepts, decay associations, decay episodes.
    void consolidate();

    /// Selective forgetting: drops low-activation episodes and stale concepts.
    std::size_t forget();

    /// Detects inconsistencies between memory layers.
    [[nodiscard]] std::vector<Contradiction> check_consistency() const;

    /// Records a prediction and returns its id so it can be resolved later.
    std::uint64_t record_prediction(const std::string& statement,
                                    const std::vector<ConceptId>& context, double probability);
    bool resolve_prediction(std::uint64_t id, bool actual);

    [[nodiscard]] EpisodicMemory& episodic() noexcept { return episodic_; }
    [[nodiscard]] SemanticMemory& semantic() noexcept { return semantic_; }
    [[nodiscard]] AssociativeMemory& associative() noexcept { return associative_; }
    [[nodiscard]] ProceduralMemory& procedural() noexcept { return procedural_; }
    [[nodiscard]] PredictiveMemory& predictive() noexcept { return predictive_; }

    [[nodiscard]] const EpisodicMemory& episodic() const noexcept { return episodic_; }
    [[nodiscard]] const SemanticMemory& semantic() const noexcept { return semantic_; }
    [[nodiscard]] const AssociativeMemory& associative() const noexcept { return associative_; }
    [[nodiscard]] const ProceduralMemory& procedural() const noexcept { return procedural_; }
    [[nodiscard]] const PredictiveMemory& predictive() const noexcept { return predictive_; }

    /// Serializes the whole memory to a line-based format. Covers all five
    /// subsystems: episodes, associations, procedures and predictions. Semantic
    /// memory wraps the AtomStore, which Nexus::save() already serializes, so it
    /// needs no separate block here.
    [[nodiscard]] std::string serialize() const;
    void deserialize(const std::string& data);

    /// Provides the old-id -> new-id mapping produced while reloading the atom
    /// store, so episodes restored afterwards point at live concepts instead of
    /// dangling ids. Cleared automatically after the next deserialize().
    void set_id_remap(const std::unordered_map<std::uint64_t, std::uint64_t>& remap) {
        idMap_ = remap;
    }

private:
    AtomStore& store_;
    Config config_;
    EpisodicMemory episodic_;
    SemanticMemory semantic_;
    AssociativeMemory associative_;
    ProceduralMemory procedural_;
    PredictiveMemory predictive_;
    std::uint64_t consolidationCounter_{0};
    std::unordered_map<std::uint64_t, std::uint64_t> idMap_;
};

}  // namespace nexus
