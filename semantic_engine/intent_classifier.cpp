#include "semantic_engine/intent_classifier.hpp"

#include "cognitive_atoms/concept.hpp"

#include <algorithm>

namespace nexus {

const char* to_string(Intent intent) noexcept {
    switch (intent) {
        case Intent::Unknown: return "unknown";
        case Intent::Assertion: return "assertion";
        case Intent::Question: return "question";
        case Intent::Command: return "command";
        case Intent::Definition: return "definition";
        case Intent::Comparison: return "comparison";
        case Intent::CausalQuery: return "causal_query";
        case Intent::Prediction: return "prediction";
        case Intent::Hypothesis: return "hypothesis";
        case Intent::Greeting: return "greeting";
        case Intent::Meta: return "meta";
    }
    return "unknown";
}

namespace {

bool contains_any(const std::string& haystack, const std::vector<std::string>& needles) {
    return std::any_of(needles.begin(), needles.end(),
                       [&](const std::string& n) { return haystack.find(n) != std::string::npos; });
}

}  // namespace

IntentResult IntentClassifier::classify(const std::string& text,
                                        const ParsedSentence& parsed) const {
    IntentResult r;
    const std::string lower = canonicalize(text);

    if (lower.empty()) {
        r.intent = Intent::Unknown;
        r.confidence = 0.1;
        r.rationale = "texto vacío";
        return r;
    }

    if (contains_any(lower, {"hola", "buenas", "buenos dias", "buenas tardes", "hey"})) {
        r.intent = Intent::Greeting;
        r.confidence = 0.85;
        r.rationale = "saludo detectado";
        return r;
    }

    const bool is_question = text.find('?') != std::string::npos ||
                             contains_any(lower, {"que ", "quien", "como ", "cuando", "donde",
                                                  "cual", "cuanto", "por que"});

    if (contains_any(lower, {"que eres", "quien eres", "como funcionas", "que puedes hacer",
                             "como piensas"})) {
        r.intent = Intent::Meta;
        r.confidence = 0.9;
        r.rationale = "pregunta sobre el propio sistema";
        return r;
    }

    if (contains_any(lower, {"por que", "que causa", "que provoca", "a causa de"})) {
        r.intent = Intent::CausalQuery;
        r.confidence = 0.85;
        r.rationale = "marcador causal interrogativo";
        return r;
    }

    if (contains_any(lower, {"que pasara", "que pasaria", "que ocurrira", "si "}) && is_question) {
        r.intent = Intent::Prediction;
        r.confidence = 0.75;
        r.rationale = "escenario hipotético futuro";
        return r;
    }

    if (contains_any(lower, {"y si", "supongamos", "imagina que", "que tal si"})) {
        r.intent = Intent::Hypothesis;
        r.confidence = 0.8;
        r.rationale = "formulación hipotética";
        return r;
    }

    if (contains_any(lower, {"es mayor", "es menor", "se parece", "es como", "diferencia entre",
                             "en que se diferencia"})) {
        r.intent = Intent::Comparison;
        r.confidence = 0.75;
        r.rationale = "estructura comparativa";
        return r;
    }

    // Definitional pattern: X es (un|una) Y
    if (parsed.root >= 0) {
        const auto& root = parsed.nodes[static_cast<std::size_t>(parsed.root)];
        if (root.pos == PartOfSpeech::Verb && root.lemma == "ser") {
            const auto subj = parsed.first_child(parsed.root, "nsubj");
            const auto obj = parsed.first_child(parsed.root, "dobj");
            if (subj && obj) {
                r.intent = Intent::Definition;
                r.confidence = 0.8;
                r.rationale = "patrón definicional 'X es Y'";
                return r;
            }
        }
    }

    if (is_question) {
        r.intent = Intent::Question;
        r.confidence = 0.7;
        r.rationale = "signo interrogativo o palabra interrogativa";
        return r;
    }

    // Imperative: root verb with no subject.
    if (parsed.root >= 0 && parsed.nodes[static_cast<std::size_t>(parsed.root)].pos ==
                                PartOfSpeech::Verb) {
        if (!parsed.first_child(parsed.root, "nsubj")) {
            r.intent = Intent::Command;
            r.confidence = 0.6;
            r.rationale = "verbo principal sin sujeto explícito";
            return r;
        }
    }

    r.intent = Intent::Assertion;
    r.confidence = 0.65;
    r.rationale = "oración declarativa";
    return r;
}

}  // namespace nexus
