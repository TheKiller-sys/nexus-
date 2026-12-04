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

namespace nexus {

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

private:
    [[nodiscard]] SemanticFrame build_frame(const std::string& sentence);
    [[nodiscard]] AmbiguityReport measure_ambiguity(const ParsedSentence& parsed,
                                                    const SemanticFrame& frame) const;
    [[nodiscard]] ConceptKind infer_kind(PartOfSpeech pos) const;

    AtomStore& store_;
    Config config_;
    Lexicon lexicon_;
    Parser parser_;
    EntityExtractor extractor_;
    IntentClassifier classifier_;
    AmbiguityReport ambiguity_;

    std::optional<SemanticFrame> previous_;
    std::vector<std::string> pending_pronouns_;
};

}  // namespace nexus
