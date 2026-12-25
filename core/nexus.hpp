#pragma once

#include "analytical_core/analytical_core.hpp"
#include "cognitive_atoms/atom_store.hpp"
#include "cognitive_atoms/rule.hpp"
#include "cognitive_evolution/evolution.hpp"
#include "cognitive_synthesis/chain_audit.hpp"
#include "cognitive_synthesis/synthesis.hpp"
#include "decision_engine/decision_engine.hpp"
#include "discovery_engine/discovery_engine.hpp"
#include "domain_knowledge/compositional_synthesis.hpp"
#include "domain_knowledge/domain_knowledge.hpp"
#include "domain_knowledge/semantic_programming.hpp"
#include "intuitive_core/intuitive_core.hpp"
#include "language_engine/language_engine.hpp"
#include "lm/language_model.hpp"
#include "memory_engine/memory_engine.hpp"
#include "neural/substrate.hpp"
#include "prediction_engine/prediction_engine.hpp"
#include "domain_knowledge/composable_shape.hpp"
#include "reasoning_engine/composition_solver.hpp"
#include "reasoning_engine/conceptual_retrieval.hpp"
#include "reasoning_engine/generalization.hpp"
#include "reasoning_engine/intent_decomposition.hpp"
#include "reasoning_engine/reasoning_engine.hpp"
#include "self_organizing_cognition/self_organizing.hpp"
#include "semantic_engine/semantic_engine.hpp"
#include "system_model/engineering_reasoning.hpp"
#include "system_model/system_model.hpp"

#include <memory>
#include <optional>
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
        std::size_t wordsLearned{0};  ///< new lexicon entries acquired this turn
    };
    LearningResult learn(const std::string& text);

    /// Full conversational turn: understand -> think -> respond.
    Response respond(const std::string& input);

    /// Declares a specific sense of a polysemous word. "banco#financiero" and
    /// "banco#asiento" become distinct concepts that share the same canonical
    /// form. Returns the id of the sense concept (created or existing).
    /// This is the explicit entry point; automatic sense disambiguation from
    /// context is not implemented yet.
    ConceptId teach_sense(const std::string& word, const std::string& sense_id,
                          const std::string& context = "");

    /// Asks a question and gets a structured answer without the conversational
    /// wrapper.
    Response query(const std::string& question);

    /// Runs a discovery cycle and returns the hypotheses found.
    std::vector<Hypothesis> discover(std::size_t limit = 5);

    /// Runs a prediction over the given concepts.
    Prediction predict(const std::vector<ConceptId>& variables, std::size_t horizon = 3);

    /// Runs an evolution cycle (consolidation + degradation guard).
    void evolve();

    // --- New capabilities (blocks B, C, D, E, F, H, I) ---------------------

    /// Builds the system model from current knowledge.
    [[nodiscard]] SystemModel system_model() const;

    /// What breaks if `change` changes, in propagation order.
    [[nodiscard]] std::vector<ConceptId> impact_of(ConceptId change) const;

    /// What must hold before `goal`, in the order it must happen.
    [[nodiscard]] std::vector<ConceptId> prerequisites_of(ConceptId goal) const;

    /// Traces a symptom back to its root cause.
    [[nodiscard]] AnalyticalCore::RootCause root_cause(ConceptId symptom,
                                                       std::size_t maxDepth = 4);

    /// Counterfactual simulation.
    [[nodiscard]] PredictionEngine::Counterfactual what_if(ConceptId changed, double newValue,
                                                           ConceptId query);

    /// Learns an explicit rule from examples.
    [[nodiscard]] Rule learn_rule(const std::vector<ConceptId>& examples, ConceptId consequent);

    /// Registers a correction the user made to the system's output.
    void correct(const std::string& input, const std::string& wrong, const std::string& right);

    /// Contradictions detected while learning, most recent last.
    [[nodiscard]] std::vector<CognitiveEvolution::ContradictionNote> contradictions() const;

    /// Verifies the persisted state round-trips: save, reload into a fresh
    /// instance and confirm the same knowledge is retrievable. Returns true when
    /// the state survives the trip intact.
    [[nodiscard]] bool verify_persistence();

    /// Induces a principle from observed cases: the structure they share with
    /// the varying part marked as a variable. Registers the result as a Rule so
    /// it can be applied later.
    [[nodiscard]] InducedPrinciple induce_from(const std::vector<ObservedCase>& cases);

    /// Applies an induced principle to a new subject, returning the predicted
    /// relation when the principle covers it.
    [[nodiscard]] std::optional<RelationKind> apply_principle(const InducedPrinciple& principle,
                                                              ConceptId subject) const;

    /// Applies an analogical transfer into the store.
    std::vector<RelationId> transfer_knowledge(ConceptId source, ConceptId target);

    /// Applies a structurally validated transfer into the store. Uses the
    /// generalization engine's structural gate: only relations that make up the
    /// shared shape are copied, with reduced confidence and inference provenance.
    /// Returns the ids of the relations created (empty when the transfer is not
    /// structurally justified).
    std::vector<RelationId> transfer_structural(ConceptId source, ConceptId target);

    /// Materializes a conceptual combination as a new concept.
    ConceptId combine(ConceptId a, ConceptId b);

    /// Audits a reasoning chain for structural validity.
    [[nodiscard]] ChainAudit audit(const ReasoningChain& chain) const;

    // --- Domain knowledge: code generation (blocks J, K, L, M, N) ---------

    /// Ingests a real project tree as a corpus of code and error patterns.
    domain::CorpusReport ingest_project(const std::string& project, const std::string& root,
                                        std::size_t maxFiles = 0);

    /// Generates code for an intent, grounded on the ingested corpus.
    domain::GenerationResult generate_code(
        const std::string& intent, domain::Competence competence, const std::string& language,
        const std::vector<std::pair<std::string, std::string>>& values);

    /// Records whether a generation was accepted, so the mapping learns.
    void code_feedback(const std::string& intent, const std::string& pattern_id, bool accepted);

    /// Diagnoses a build/typecheck log against known error patterns.
    [[nodiscard]] std::vector<domain::ErrorPattern> diagnose(const std::string& log) const;

    /// Order in which the domain concepts must be learned to reach `target`.
    [[nodiscard]] std::vector<std::string> learning_path(const std::string& target) const;

    /// Prerequisites missing for `target`, given what is already known.
    [[nodiscard]] std::vector<std::string> learning_gaps(const std::string& target) const;

    /// Domain knowledge summary: patterns, errors, ontology, mappings.
    [[nodiscard]] std::string domain_summary() const;

    // --- F7: gramáticas enseñadas (lenguajes nunca vistos en corpus) --------

    /// Enseña una gramática formal. Tras esto, `generate_code` puede derivar
    /// código para ese lenguaje aunque no exista en ningún corpus.
    void learn_grammar(const std::string& name, const std::string& rules_text);

    /// Deriva un programa desde una gramática enseñada, sin corpus.
    domain::DerivedProgram derive_from_grammar(
        const std::string& grammar_name, const std::string& intent,
        const std::vector<std::pair<std::string, std::string>>& values) const;

    // --- §7: motores de ingeniería conectados al ciclo cognitivo -----------

    /// Analiza la arquitectura de un proyecto dado como lista de (ruta, fuente).
    [[nodiscard]] std::vector<ArchitecturalFinding> analyze_project(
        const std::string& name,
        const std::vector<std::pair<std::string, std::string>>& files) const;

    /// Comprende un componente concreto de un fuente dado.
    [[nodiscard]] std::optional<ComponentUnderstanding> comprehend(
        const std::string& source_name, const std::string& source,
        const std::string& component) const;

    /// Impacto de cambiar un componente dentro de un proyecto.
    [[nodiscard]] ImpactAnalysis impact_of_project_change(
        const std::string& name, const std::vector<std::pair<std::string, std::string>>& files,
        const std::string& target) const;

    /// Sintetiza código desde una gramática enseñada, con verificación.
    [[nodiscard]] domain::SynthesisResult synthesize(
        const std::string& language, const std::string& grammar_name, const std::string& intent,
        const std::vector<std::pair<std::string, std::string>>& values) const;

    /// Registra un fragmento composicional reutilizable.
    bool register_fragment(domain::IRFragment fragment);

    /// Carga un proyecto (lista de ruta+fuente) para que las preguntas
    /// arquitectónicas del chat tengan sobre qué razonar.
    void load_project(const std::string& name,
                      const std::vector<std::pair<std::string, std::string>>& files);

    /// Proyecto cargado, si lo hay.
    [[nodiscard]] const std::optional<ProjectModel>& loaded_project() const noexcept {
        return project_;
    }

    /// Acceso de solo lectura a los motores nuevos, para pruebas y diagnóstico.
    [[nodiscard]] const SemanticProgrammingEngine& programming() const noexcept {
        return programming_;
    }
    [[nodiscard]] const domain::CompositionalSynthesisEngine& synthesis_engine() const noexcept {
        return synthesis_engine_;
    }
    [[nodiscard]] const EngineeringReasoningEngine& engineering() const noexcept {
        return engineering_;
    }
    [[nodiscard]] const GeneralizationEngine& generalization() const noexcept {
        return *generalization_;
    }
    /// Acceso mutable: ConceptualRetrievalEngine extrae invariantes, que
    /// registran evidencia en el motor.
    GeneralizationEngine& generalization() noexcept { return *generalization_; }

    /// Integrity report: contradictions, duplicates, degradation status.
    struct HealthReport {
        std::size_t concepts{0};
        std::size_t relations{0};
        std::size_t hypotheses{0};
        std::size_t episodes{0};
        std::size_t contradictions{0};
        std::size_t duplicates{0};
        std::size_t rules{0};
        std::size_t evidence{0};
        std::size_t predictions{0};
        std::uint64_t turns{0};
        bool degrading{false};
        double averageConfidence{0.0};
        std::string stateVersion;  // "V2" / "V1" / "none"
        std::string summary;
    };
    HealthReport health() const;

    /// Serializes all persistent state to a string.
    std::string save() const;

    /// Loads state from a string produced by save().
    bool load(const std::string& data);

    // --- Persistencia SQLite ------------------------------------------------
    /// Writes the whole learned state (conceptos, relaciones, reglas, léxico,
    /// sustrato neuronal y blobs) a una base de datos SQLite. Devuelve false y
    /// deja `error` con el motivo si algo falla.
    bool save_sqlite(const std::string& path, std::string* error = nullptr) const;

    /// Reconstruye el sistema desde la base SQLite escrita por save_sqlite().
    bool load_sqlite(const std::string& path, std::string* error = nullptr);

    // --- Sustrato neuronal (sub-simbólico) ---------------------------------
    [[nodiscard]] neural::NeuralSubstrate& neural() noexcept { return *neural_; }
    [[nodiscard]] const neural::NeuralSubstrate& neural() const noexcept { return *neural_; }

    /// Vecinos más cercanos de un concepto por similitud hipervectorial. Es la
    /// generalización del sustrato: no depende de aristas explícitas.
    [[nodiscard]] std::vector<neural::SimilarConcept> neural_neighbours(ConceptId seed,
                                                                       std::size_t k = 5) const;

    /// Analogía a:b::c:? resuelta por bind/unbind. nullopt si falta un término.
    [[nodiscard]] std::optional<neural::SimilarConcept> neural_analogy(ConceptId a, ConceptId b,
                                                                      ConceptId c) const;

    /// Anticipa el siguiente concepto a partir de un contexto ordenado.
    [[nodiscard]] std::optional<neural::SimilarConcept> neural_predict(
        const std::vector<ConceptId>& context) const;

    // --- Modelo de lenguaje neuronal (la gramática que aprende a hablar) ----

    /// Configura el modelo si aún no está entrenado (dimensión de embedding y
    /// de la celda GRU). No entrena nada por sí solo.
    void lm_configure(int dim = 32, int hidden = 64, double learningRate = 0.05);

    /// Entrena el modelo sobre `text`. Cada llamada suma pasadas: lo que se
    /// aprende leyendo (web, corpus, conversación) se acumula en los pesos.
    lm::TrainReport lm_train(const std::string& text, int epochs = 3, std::size_t window = 24,
                             std::size_t maxSteps = 4000);

    /// Genera texto libre a partir de un prompt: la continuación la produce la
    /// red, no una plantilla.
    [[nodiscard]] std::string lm_generate(const std::string& prompt,
                                          const lm::SampleOptions& options = {}) const;

    /// Respuesta generativa: arma el prompt con lo que el grafo sabe del tema
    /// (conceptos y rasgos relacionados) y deja que el modelo continúe.
    /// Cadena vacía si el modelo no está entrenado.
    [[nodiscard]] std::string lm_respond(const std::string& input,
                                         const lm::SampleOptions& options = {}) const;

    [[nodiscard]] bool lm_ready() const noexcept;
    [[nodiscard]] std::size_t lm_vocab_size() const noexcept;
    [[nodiscard]] std::size_t lm_parameter_count() const noexcept;
    [[nodiscard]] std::uint64_t lm_tokens_seen() const noexcept;
    [[nodiscard]] double lm_perplexity(const std::string& text) const;

    /// Guarda el modelo entrenado en la base SQLite (tabla lm_models).
    bool lm_save(const std::string& path, std::string* error = nullptr) const;
    /// Restaura el último modelo guardado en la base SQLite.
    bool lm_load(const std::string& path, std::string* error = nullptr);

    /// Direct access to subsystems for advanced use and testing.
    /// `atoms()` is read-only: mutation must go through Nexus methods so that
    /// invariants (indexes, counters, contradiction detection) stay consistent.
    [[nodiscard]] const AtomStore& atoms() const noexcept { return *store_; }
    /// Mutable handle for tests and internal tools. Not part of the stable API.
    AtomStore& atoms_mutable() noexcept { return *store_; }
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
    domain::DomainKnowledge& domain() noexcept { return *domain_; }
    [[nodiscard]] const domain::DomainKnowledge& domain() const noexcept { return *domain_; }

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
    std::unique_ptr<domain::DomainKnowledge> domain_;
    /// Sub-symbolic substrate: distributed representations + Hebbian memory.
    std::unique_ptr<neural::NeuralSubstrate> neural_;
    /// Neural language model: the grammar the system learns to speak with.
    lm::LanguageModel lm_;
    /// Perplexity of the last training pass, kept so it can be persisted.
    double lmLastPerplexity_{0.0};
    /// Bounded buffer of everything the system has read. It is the corpus the
    /// vocabulary is rebuilt from when the current one is too narrow.
    std::string lmCorpus_;

    // --- §7: motores de ingeniería, síntesis y generalización --------------
    SemanticProgrammingEngine programming_;
    domain::CompositionalSynthesisEngine synthesis_engine_;
    EngineeringReasoningEngine engineering_;
    std::unique_ptr<GeneralizationEngine> generalization_;

    /// Dispatches a §7 shape to its engine. Returns true when the turn was
    /// answered here and `response` is final.
    bool dispatch_engineering(ProblemShape shape, const std::string& input, Response& response);

    /// §C: detecta el lenguaje destino de una petición de síntesis. Cadena vacía
    /// si no se nombra ninguno; el llamador usa entonces la primera gramática.
    [[nodiscard]] std::string detect_language(const std::string& text) const;

    /// §Fase 5/6: pipeline conceptual nativo. Recupera contexto del grafo,
    /// descompone la intención, compone shapes y materializa un AST.
    /// Devuelve nullopt si no hay cadena válida; el llamador decide el fallback.
    struct ConceptualSolve {
        reasoning::CompositionResult composition;
        reasoning::ConceptualContext context;
        reasoning::DecomposedIntent intent;
    };
    [[nodiscard]] std::optional<ConceptualSolve> synthesize_conceptual(
        const std::string& input, const SemanticFrame& frame) const;

    /// Catálogo de shapes componibles. Se construye una sola vez.
    domain::composable::ShapeCatalog shape_catalog_;

    ExecutionContext context_;
    std::uint64_t turns_{0};
    /// Counts learn() calls so the discovery pass runs every N inputs instead
    /// of on every one.
    std::uint64_t learnCount_{0};
    /// Version tag of the last state written or read ("V2", "V1", or empty).
    std::string state_version_;

    /// Project currently loaded for architectural questions. Empty until
    /// `load_project()` is called; §7 shapes answer honestly when it is absent.
    std::optional<ProjectModel> project_;

    /// Last source block pasted into the conversation. `CodeComprehension`
    /// questions ("que es X en el codigo") reason over this buffer, so the
    /// user can paste code and then ask about it without a project on disk.
    std::string last_code_;

    /// True when `text` looks like source code rather than a question in
    /// natural language. Structural, not keyword based: it needs a
    /// declaration, an include/import, or a brace/indent block.
    [[nodiscard]] static bool looks_like_code(const std::string& text);

public:
    /// Size of the code buffer, for tests and diagnostics.
    [[nodiscard]] std::size_t buffered_code_size() const noexcept { return last_code_.size(); }
};

}  // namespace nexus
