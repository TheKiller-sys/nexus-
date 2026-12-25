#pragma once

#include "cognitive_atoms/concept.hpp"
#include <string>
#include <unordered_map>
#include <vector>

namespace nexus {

enum class PartOfSpeech {
    Unknown,
    Noun,
    Verb,
    Adjective,
    Adverb,
    Determiner,
    Preposition,
    Conjunction,
    Pronoun,
    Number,
    Punctuation,
};

[[nodiscard]] const char* to_string(PartOfSpeech pos) noexcept;

/// Lexical entry for one word form. The lexicon is rule-based: closed-class
/// words are listed explicitly, open-class words are inferred from suffixes and
/// from the concepts already present in the atom store.
struct LexEntry {
    std::string lemma;
    PartOfSpeech pos{PartOfSpeech::Unknown};
    std::vector<std::string> features;  ///< e.g. "plural", "past", "negation"
    double frequency{0.0};
    bool learned{false};  ///< true if acquired at runtime, false if seeded
};

/// A rule-based lexical analyzer. This is what lets NEXUS interpret language
/// without an external model: morphology by suffix rules, closed-class lookup,
/// and a fallback that treats unknown words as nouns and lets the concept store
/// resolve them.
class Lexicon {
public:
    Lexicon();

    /// Returns the entry for a lowercase word, inferring POS if unknown.
    [[nodiscard]] LexEntry lookup(const std::string& lower) const;

    /// True when the word is explicitly registered (seed or learned). Unlike
    /// lookup(), this never infers: it answers "do I actually know this word?".
    [[nodiscard]] bool contains(const std::string& lower) const {
        return entries_.find(lower) != entries_.end();
    }

    /// Registers a word explicitly. Used when the user teaches new vocabulary.
    void add(std::string lower, LexEntry entry);

    [[nodiscard]] bool is_stopword(const std::string& lower) const;
    [[nodiscard]] bool is_negation(const std::string& lower) const;
    [[nodiscard]] bool is_question_word(const std::string& lower) const;

    /// Registers a word acquired at runtime. If the word already exists as a
    /// seed entry it is left untouched (seeds are immutable). If it exists as a
    /// learned entry its frequency is reinforced. Returns true when the word
    /// was not previously known.
    bool learn_word(const std::string& lower, PartOfSpeech pos, double confidence_boost);

    /// Serializes only the learned entries (not the seeds) as one text block.
    [[nodiscard]] std::string serialize_learned() const;

    /// Merges a serialized block into the current state. Seed entries are never
    /// overwritten. Malformed lines are skipped.
    void deserialize_learned(const std::string& blob);

    [[nodiscard]] std::size_t learned_size() const noexcept;

    /// Maps a verb form to its base form using suffix rules.
    [[nodiscard]] std::string lemmatize_verb(const std::string& lower) const;
    [[nodiscard]] std::string lemmatize_noun(const std::string& lower) const;

    [[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }

private:
    void seed_closed_class();
    void seed_common();

    std::unordered_map<std::string, LexEntry> entries_;
};

}  // namespace nexus
