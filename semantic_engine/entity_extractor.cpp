#include "semantic_engine/entity_extractor.hpp"

#include "cognitive_atoms/concept.hpp"

#include <algorithm>
#include <cctype>
#include <unordered_set>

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

    // Merge copula+adjective nominal phrases: "ser vivo", "ser humano".
    // El parser clasifica "ser" como verbo copulativo y "vivo" como adjetivo
    // suelto, asi que "un animal es un ser vivo" produce "animal IsA vivo"
    // en vez de "animal IsA ser vivo". Aqui fusionamos el par en una mencion
    // unica cuando "ser" aparece como verbo y le sigue un adjetivo (o un
    // sustantivo que forme parte de un bigrama conocido). Se aplica tambien a
    // bigramas nominales conocidos: "inteligencia artificial", "red neuronal",
    // "agujero negro", "campo magnetico", "lengua natural".
    static const std::unordered_set<std::string> known_bigrams = {
        "ser vivo", "ser humano", "ser animado",
        "inteligencia artificial", "red neuronal", "agujero negro",
        "campo magnetico", "lengua natural", "lenguaje natural",
        "machine learning", "deep learning",
    };
    {
        std::vector<EntityMention> next;
        next.reserve(merged.size());
        for (std::size_t k = 0; k < merged.size(); ++k) {
            const std::size_t nodeIdx = merged[k].tokenIndex;
            const bool has_next = k + 1 < merged.size() &&
                                  merged[k + 1].tokenIndex == nodeIdx + 1;
            if (!has_next) {
                next.push_back(merged[k]);
                continue;
            }
            const auto& n0 = parsed.nodes[nodeIdx];
            const auto& n1 = parsed.nodes[nodeIdx + 1];
            const std::string pair = canonicalize(n0.text + " " + n1.text);
            const bool is_ser_adj =
                n0.pos == PartOfSpeech::Verb && n0.lemma == "ser" &&
                n1.pos == PartOfSpeech::Adjective;
            const bool is_known = known_bigrams.count(pair) > 0;
            if (is_ser_adj || is_known) {
                EntityMention joined = merged[k];
                joined.surface += " " + merged[k + 1].surface;
                joined.canonical = pair;
                joined.confidence = std::min(1.0, joined.confidence + 0.1);
                joined.tokenSpan = merged[k].tokenSpan + merged[k + 1].tokenSpan;
                next.push_back(std::move(joined));
                ++k;
                continue;
            }
            next.push_back(merged[k]);
        }
        merged.swap(next);
    }

    // Merge nominal phrases: Noun + Preposition + Noun -> one mention.
    // "visor de imagenes", "lenguaje de programacion", "gestion de memoria".
    // Sin esto, cada sustantivo se trata como entidad independiente y las
    // relaciones se cuelgan del token mas probable en vez de la frase completa.
    // Se repite hasta estabilizar para cubrir cadenas de mas de un enlace
    // ("sistema de gestion de memoria").
    static const auto is_link = [](PartOfSpeech p) { return p == PartOfSpeech::Preposition; };
    bool changed = true;
    while (changed) {
        changed = false;
        std::vector<EntityMention> next;
        next.reserve(merged.size());
        for (std::size_t k = 0; k < merged.size(); ++k) {
            // Necesitamos el nodo siguiente al actual en el parse para saber si
            // hay preposicion de enlace y luego otro sustantivo.
            const std::size_t nodeIdx = merged[k].tokenIndex;
            const bool can_chain =
                k + 1 < merged.size() &&
                merged[k + 1].tokenIndex == nodeIdx + 2 &&
                nodeIdx + 2 < parsed.nodes.size() &&
                is_link(parsed.nodes[nodeIdx + 1].pos) &&
                merged[k].type != "proper" && merged[k + 1].type != "proper";
            if (can_chain) {
                EntityMention joined = merged[k];
                joined.surface += " " + parsed.nodes[nodeIdx + 1].text + " " +
                                  merged[k + 1].surface;
                joined.canonical = canonicalize(joined.surface);
                joined.confidence = std::min(1.0, joined.confidence + 0.05);
                joined.tokenSpan = merged[k].tokenSpan + 1 + merged[k + 1].tokenSpan;
                next.push_back(std::move(joined));
                ++k;  // consumimos el siguiente tambien
                changed = true;
                continue;
            }
            next.push_back(merged[k]);

        }
        merged.swap(next);
    }

    (void)text;
    return merged;
}


}  // namespace nexus
