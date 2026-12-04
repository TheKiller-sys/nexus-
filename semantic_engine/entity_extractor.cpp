#include "semantic_engine/entity_extractor.hpp"

#include "cognitive_atoms/concept.hpp"

#include <cctype>

namespace nexus {

std::string EntityExtractor::infer_type(const std::string& surface, PartOfSpeech pos) {
    if (pos == PartOfSpeech::Number) return "quantity";
    if (surface.empty()) return "unknown";
    const unsigned char first = static_cast<unsigned char>(surface[0]);
    if (std::isupper(first)) {
        // Capitalized mid-sentence words are usually proper nouns.
        return "proper";
    }
    return "thing";
}

std::vector<EntityMention> EntityExtractor::extract(const std::string& text,
                                                    const ParsedSentence& parsed) const {
    std::vector<EntityMention> out;
    for (std::size_t i = 0; i < parsed.nodes.size(); ++i) {
        const auto& n = parsed.nodes[i];
        if (n.pos == PartOfSpeech::Noun || n.pos == PartOfSpeech::Number) {
            EntityMention m;
            m.surface = n.text;
            m.canonical = canonicalize(n.text);
            m.type = infer_type(n.text, n.pos);
            m.tokenIndex = i;
            m.confidence = n.pos == PartOfSpeech::Noun ? 0.7 : 0.6;
            out.push_back(std::move(m));
        }
    }

    // Merge consecutive capitalized tokens into a single mention.
    std::vector<EntityMention> merged;
    for (const auto& m : out) {
        if (!merged.empty() && merged.back().type == "proper" && m.type == "proper" &&
            m.tokenIndex == merged.back().tokenIndex + 1) {
            merged.back().surface += " " + m.surface;
            merged.back().canonical = canonicalize(merged.back().surface);
            merged.back().confidence = std::min(1.0, merged.back().confidence + 0.1);
            continue;
        }
        merged.push_back(m);
    }
    (void)text;
    return merged;
}

}  // namespace nexus
