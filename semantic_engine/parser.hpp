#pragma once

#include "semantic_engine/lexicon.hpp"
#include "semantic_engine/tokenizer.hpp"

#include <optional>
#include <string>
#include <vector>

namespace nexus {

/// A parsed syntactic unit. The parser produces a shallow dependency structure:
/// enough to extract subject-verb-object triples and modifier attachments
/// without needing a full grammar formalism.
struct ParseNode {
    std::string text;
    std::string lemma;
    PartOfSpeech pos{PartOfSpeech::Unknown};
    int head{-1};         ///< index of the governing node, -1 for root
    std::string deprel;   ///< "nsubj", "dobj", "amod", "prep", "root", ...
    bool negated{false};
};

struct ParsedSentence {
    std::string raw;
    std::vector<ParseNode> nodes;
    int root{-1};

    [[nodiscard]] std::vector<int> children_of(int index) const;
    [[nodiscard]] std::optional<int> first_child(int index, const std::string& deprel) const;
    [[nodiscard]] std::vector<std::string> lemmas() const;
};

/// Rule-based shallow dependency parser. Strategy:
///   1. find the main verb (or copula) as root
///   2. attach the noun phrase before it as subject
///   3. attach noun phrases after it as objects, respecting prepositions
///   4. attach adjectives to the nearest noun
///
/// This is intentionally not a statistical parser: it is deterministic,
/// inspectable and debuggable, which is what a cognitive architecture needs.
class Parser {
public:
    explicit Parser(const Lexicon& lexicon);

    [[nodiscard]] ParsedSentence parse(const std::string& sentence) const;

private:
    const Lexicon& lexicon_;
};

}  // namespace nexus
