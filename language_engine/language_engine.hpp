#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "cognitive_synthesis/synthesis.hpp"
#include "language_engine/generator.hpp"
#include "semantic_engine/semantic_engine.hpp"

#include <optional>
#include <string>
#include <vector>

namespace nexus {

/// A conversational turn: what the user said, what was understood, what was
/// answered.
struct Turn {
    std::string input;
    SemanticFrame frame;
    Thought thought;
    std::string output;
    std::int64_t timestampMs{0};
};

/// The language engine facade. It bridges perception (semantic engine) and
/// production (generator), and maintains conversational context so references
/// across turns resolve.
class LanguageEngine {
public:
    LanguageEngine(AtomStore& store, SemanticEngine& semantic, Config config = default_config());

    /// Understands an utterance without generating a response.
    [[nodiscard]] SemanticFrame understand(const std::string& text);

    /// Verbalizes a thought.
    [[nodiscard]] std::string express(const Thought& thought,
                                      const GenerationOptions& options = {}) const;

    /// Records a completed turn and updates conversational context.
    void record_turn(Turn turn);

    /// Returns the concepts currently in focus, most recent first.
    [[nodiscard]] std::vector<ConceptId> focus() const;

    /// Resolves a pronoun against the conversational focus.
    [[nodiscard]] std::optional<ConceptId> resolve_pronoun(const std::string& pronoun) const;

    /// Detects whether the current utterance refers to something said earlier.
    [[nodiscard]] bool refers_to_previous(const SemanticFrame& frame) const;

    /// Full conversation history.
    [[nodiscard]] const std::vector<Turn>& history() const noexcept { return history_; }

    /// Adapts the generation register based on the user's language complexity.
    void adapt_register(const std::string& userText);

    [[nodiscard]] const GenerationOptions& options() const noexcept { return options_; }

    /// Persistable slice of the conversational state. The full Turn carries a
    /// SemanticFrame and a Thought, which are large and derived; keeping them
    /// would bloat the state file and couple persistence to internal structs.
    /// What actually needs to survive a restart is the focus set (so pronouns
    /// still resolve) and a short tail of the dialogue for context.
    struct Snapshot {
        struct Line {
            std::string input;
            std::string output;
            std::int64_t timestampMs{0};
        };
        std::vector<ConceptId> focus;
        std::vector<Line> tail;
        double registerLevel{0.5};
    };

    [[nodiscard]] Snapshot snapshot() const;
    /// `remap` translates focus ids from the pre-save store to the reloaded one.
    void restore(const Snapshot& snap,
                 const std::unordered_map<std::uint64_t, std::uint64_t>& remap = {});

private:
    AtomStore& store_;
    SemanticEngine& semantic_;
    Config config_;
    GenerationOptions options_;
    std::vector<Turn> history_;
    std::vector<ConceptId> focus_;
    static constexpr std::size_t kMaxHistory = 200;
};

}  // namespace nexus
