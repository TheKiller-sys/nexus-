#pragma once

#include "semantic_engine/parser.hpp"

#include <string>
#include <vector>

namespace nexus {

/// An entity mention found in text.
struct EntityMention {
    std::string surface;      ///< as it appeared
    std::string canonical;
    std::string type;         ///< "person", "place", "thing", "unknown"
    std::size_t tokenIndex{0};
    double confidence{0.5};
};

/// Extracts entity mentions using capitalization heuristics, lexicon lookup and
/// the concept store. No NER model: rules plus existing knowledge.
class EntityExtractor {
public:
    EntityExtractor() = default;

    [[nodiscard]] std::vector<EntityMention> extract(const std::string& text,
                                                     const ParsedSentence& parsed) const;

private:
    [[nodiscard]] static std::string infer_type(const std::string& surface, PartOfSpeech pos);
};

}  // namespace nexus
