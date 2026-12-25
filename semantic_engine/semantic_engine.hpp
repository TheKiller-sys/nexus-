#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "core/types.hpp"
#include "infrastructure/config.hpp"
#include "semantic_engine/entity_extractor.hpp"
#include "semantic_engine/intent_classifier.hpp"
#include "semantic_engine/lexicon.hpp"
#include "semantic_engine/parser.hpp"
#include "semantic_engine/tokenizer.hpp"

#include <optional>
#include <string>
#include <vector>
#include <map>

namespace nexus {

/// One explicit reading of an ambiguous utterance. NEXUS does not guess the
/// user's intent silently: it enumerates plausible readings, states what each
/// one assumes, and lets the user pick. This is the deliberate alternative to
/// statistical intent guessing.
struct Interpretation {
    std::string reading;              ///< "quieres que X haga Y"
    double plausibility{0.5};         ///< [0,1], ranking hint
    std::vector<std::string> assumes; ///< what this reading takes for granted
};

/// A semantic frame: the meaning of one sentence, expressed as concepts plus
/// role bindings. This is what the reasoning engines consume — not text.
struct SemanticFrame {
    std::string source;
    Intent intent{Intent::Unknown};
    double intentConfidence{0.5};

    std::optional<ConceptId> predicate;   ///< main verb / relation carrier
    std::optional<ConceptId> agent;       ///< subject
    std::optional<ConceptId> patient;     ///< direct object
    std::vector<ConceptId> entities;      ///< all mentioned concepts
    std::vector<RelationId> relations;    ///< relations asserted by the sentence

    bool negated{false};
    double ambiguity{0.0};                ///< [0,1], higher = more readings
    /// True when the sentence carries no content of its own and only makes
    /// sense against the previous turn ("¿y eso?", "y él?"). Set by
    /// resolve_references() before any inherited concept is bound.
    bool anaphoric{false};
    std::vector<std::string> unresolved;  ///< surface forms with no concept

    // --- Negotiated intent (block A) ---------------------------------------
    /// Explicit restrictions the user stated: "sin usar X", "máximo Y".
    std::vector<std::string> constraints;
    /// What the user wants to achieve, in their own words.
    std::vector<std::string> objectives;
    /// What is missing before the system can act. Empty means actionable.
    std::vector<std::string> missing;
    /// [0,1]. 1 = fully specified, <0.5 = must ask before acting.
    double completeness{1.0};
    /// Candidate readings when the frame is incomplete.
    std::vector<Interpretation> interpretations;

    Provenance provenance;

    [[nodiscard]] bool empty() const noexcept {
        return entities.empty() && !predicate.has_value() && relations.empty();
    }
    [[nodiscard]] std::string to_string() const;
};

/// Ambiguity report for a parsed utterance.
struct AmbiguityReport {
    double score{0.0};
    std::vector<std::string> reasons;
    [[nodiscard]] bool needs_clarification(double threshold = 0.6) const noexcept {
        return score >= threshold;
    }
};

/// Turns text into semantic frames and writes the resulting knowledge into the
/// atom store. This is the perception layer of NEXUS.
class SemanticEngine {
public:
    SemanticEngine(AtomStore& store, Config config = default_config());

    /// Full pipeline: tokenize -> parse -> entities -> intent -> frame.
    [[nodiscard]] SemanticFrame interpret(const std::string& text);

    /// Interprets a multi-sentence text into a sequence of frames.
    [[nodiscard]] std::vector<SemanticFrame> interpret_text(const std::string& text);

    /// Resolves pronouns and definite references against the most recent frame.
    void resolve_references(SemanticFrame& frame);

    /// Returns how ambiguous the last interpretation was.
    [[nodiscard]] const AmbiguityReport& last_ambiguity() const noexcept { return ambiguity_; }

    /// Ensures a concept exists for a surface form, creating it if needed.
    ConceptId ensure_concept(const std::string& surface, ConceptKind kind);

    /// Links a frame's concepts to knowledge already in the store.
    void associate_with_knowledge(SemanticFrame& frame);

    [[nodiscard]] const Lexicon& lexicon() const noexcept { return lexicon_; }
    [[nodiscard]] const Parser& parser() const noexcept { return parser_; }

    /// Registers the unresolved surface forms of a frame into the lexicon so
    /// subsequent interpretations can classify them. Position in the frame
    /// determines the tentative part of speech: agent/patient -> Noun,
    /// predicate -> Verb. Returns the number of newly learned words.
    std::size_t learn_unresolved(const SemanticFrame& frame);

    /// Persistence for the learned (non-seed) portion of the lexicon.
    [[nodiscard]] std::string serialize_lexicon() const { return lexicon_.serialize_learned(); }
    void deserialize_lexicon(const std::string& blob) { lexicon_.deserialize_learned(blob); }
    [[nodiscard]] std::size_t learned_lexicon_size() const noexcept {
        return lexicon_.learned_size();
    }

    // --- Negotiated intent (block A) ---------------------------------------

    /// Extracts explicit constraints and objectives from a sentence and fills
    /// frame.constraints / frame.objectives. Pure text analysis, no concepts.
    void extract_constraints(SemanticFrame& frame, const std::string& sentence) const;

    /// Computes frame.completeness and frame.missing for the frame's intent.
    void assess_completeness(SemanticFrame& frame) const;

    /// Enumerates plausible readings when the frame is incomplete. Each reading
    /// carries the assumptions it makes so the user can accept or reject it.
    void propose_interpretations(SemanticFrame& frame) const;

    /// Records that the user chose a given reading (by index). Reinforces the
    /// pattern so the same reading is ranked first next time.
    void confirm_interpretation(const std::string& source, std::size_t index);

    /// Returns the index of the reading most likely for this source, or nullopt
    /// when no correction has been recorded for it.
    [[nodiscard]] std::optional<std::size_t> preferred_interpretation(
        const std::string& source) const;

    /// Number of recorded intent corrections (for stats/diagnostics).
    [[nodiscard]] std::size_t intent_corrections() const noexcept {
        return corrections_.size();
    }

private:
    [[nodiscard]] SemanticFrame build_frame(const std::string& sentence);
    [[nodiscard]] AmbiguityReport measure_ambiguity(const ParsedSentence& parsed,
                                                    const SemanticFrame& frame) const;
    [[nodiscard]] ConceptKind infer_kind(PartOfSpeech pos) const;

    /// Detects "X es A, B, C (o|y) D" enumerations and registers the sibling
    /// categories as Opposite to each other. Returns the number of Opposite
    /// edges created. This is the "partition" mechanism: an enumeration of
    /// alternatives is evidence that the listed categories are mutually
    /// exclusive, so a later "Y es A" + "Y es B" becomes a formal contradiction
    /// (Contradiction::Type::MutuallyExclusiveCategories).
    std::size_t register_partition(const std::string& sentence);

    AtomStore& store_;
    Config config_;
    Lexicon lexicon_;
    Parser parser_;
    EntityExtractor extractor_;
    IntentClassifier classifier_;
    AmbiguityReport ambiguity_;

    std::optional<SemanticFrame> previous_;
    std::vector<std::string> pending_pronouns_;

    /// Recorded intent corrections: normalized source -> chosen reading index.
    std::map<std::string, std::size_t> corrections_;
};

}  // namespace nexus
