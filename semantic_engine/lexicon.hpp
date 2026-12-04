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

    /// Registers a word explicitly. Used when the user teaches new vocabulary.
    void add(std::string lower, LexEntry entry);

    [[nodiscard]] bool is_stopword(const std::string& lower) const;
    [[nodiscard]] bool is_negation(const std::string& lower) const;
    [[nodiscard]] bool is_question_word(const std::string& lower) const;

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
