#pragma once

#include "analytical_core/analytical_core.hpp"
#include "cognitive_atoms/atom_store.hpp"
#include "cognitive_evolution/evolution.hpp"
#include "cognitive_synthesis/synthesis.hpp"
#include "decision_engine/decision_engine.hpp"
#include "discovery_engine/discovery_engine.hpp"
#include "intuitive_core/intuitive_core.hpp"
#include "language_engine/language_engine.hpp"
#include "memory_engine/memory_engine.hpp"
#include "prediction_engine/prediction_engine.hpp"
#include "reasoning_engine/reasoning_engine.hpp"
#include "self_organizing_cognition/self_organizing.hpp"
#include "semantic_engine/semantic_engine.hpp"

#include <memory>
#include <string>
#include <vector>

namespace nexus {

/// The complete response to one input: everything the system understood,
/// thought and said.
struct Response {
    std::string text;
    SemanticFrame frame;
    Thought thought;
    ProblemShape shape{ProblemShape::Unknown};
    std::int64_t elapsedMs{0};
    std::vector<std::string> trace;
};

/// NEXUS Alpha: the integrated system. Owns every engine and wires them into a
/// single cognitive loop. This is the public entry point of the architecture.
class Nexus {
public:
    explicit Nexus(Config config = default_config());
    ~Nexus();

    Nexus(const Nexus&) = delete;
    Nexus& operator=(const Nexus&) = delete;

    /// Teaches the system a fact expressed in natural language.
    /// Returns the concepts involved and whether the input was understood.
    struct LearningResult {
        bool understood{false};
        std::vector<ConceptId> concepts;
        std::vector<RelationId> relations;
        double ambiguity{0.0};
        std::string note;
    };
    LearningResult learn(const std::string& text);

    /// Full conversational turn: understand -> think -> respond.
    Response respond(const std::string& input);

    /// Asks a question and gets a structured answer without the conversational
    /// wrapper.
    Response query(const std::string& question);

    /// Runs a discovery cycle and returns the hypotheses found.
    std::vector<Hypothesis> discover(std::size_t limit = 5);

    /// Runs a prediction over the given concepts.
    Prediction predict(const std::vector<ConceptId>& variables, std::size_t horizon = 3);

    /// Runs an evolution cycle (consolidation + degradation guard).
    void evolve();

    /// Integrity report: contradictions, duplicates, degradation status.
    struct HealthReport {
        std::size_t concepts{0};
        std::size_t relations{0};
        std::size_t hypotheses{0};
        std::size_t episodes{0};
        std::size_t contradictions{0};
        std::size_t duplicates{0};
        bool degrading{false};
        double averageConfidence{0.0};
        std::string summary;
    };
    HealthReport health() const;

    /// Serializes all persistent state to a string.
    std::string save() const;

    /// Loads state from a string produced by save().
    bool load(const std::string& data);

    /// Direct access to subsystems for advanced use and testing.
    AtomStore& atoms() noexcept { return *store_; }
    MemoryEngine& memory() noexcept { return *memory_; }
    ReasoningEngine& reasoning() noexcept { return *reasoning_; }
    SemanticEngine& semantic() noexcept { return *semantic_; }
    LanguageEngine& language() noexcept { return *language_; }
    CognitiveEvolution& evolution() noexcept { return *evolution_; }
    SelfOrganizingCognition& organizing() noexcept { return *organizing_; }
    DiscoveryEngine& discovery() noexcept { return *discovery_; }
    PredictionEngine& prediction() noexcept { return *prediction_; }
    IntuitiveCore& intuitive() noexcept { return *intuitive_; }
    AnalyticalCore& analytical() noexcept { return *analytical_; }
    DecisionEngine& decision() noexcept { return *decision_; }
    CognitiveSynthesis& synthesis() noexcept { return *synthesis_; }

    [[nodiscard]] const Config& config() const noexcept { return config_; }
    [[nodiscard]] std::uint64_t turns() const noexcept { return turns_; }

private:
    /// Seeds the store with foundational knowledge so the system is not empty
    /// on first boot. This is bootstrap ontology, not learned knowledge.
    void seed_ontology();

    Config config_;

    std::unique_ptr<AtomStore> store_;
    std::unique_ptr<MemoryEngine> memory_;
    std::unique_ptr<ReasoningEngine> reasoning_;
    std::unique_ptr<SemanticEngine> semantic_;
    std::unique_ptr<IntuitiveCore> intuitive_;
    std::unique_ptr<AnalyticalCore> analytical_;
    std::unique_ptr<DecisionEngine> decision_;
    std::unique_ptr<CognitiveSynthesis> synthesis_;
    std::unique_ptr<DiscoveryEngine> discovery_;
    std::unique_ptr<PredictionEngine> prediction_;
    std::unique_ptr<CognitiveEvolution> evolution_;
    std::unique_ptr<SelfOrganizingCognition> organizing_;
    std::unique_ptr<LanguageEngine> language_;

    ExecutionContext context_;
    std::uint64_t turns_{0};
};

}  // namespace nexus
