#include "language_engine/generator.hpp"

#include <algorithm>
#include <sstream>

namespace nexus {

LanguageGenerator::LanguageGenerator(AtomStore& store, Config config)
    : store_(store), config_(std::move(config)) {}

std::string LanguageGenerator::hedge(double confidence, bool formal) {
    if (confidence >= 0.9) return formal ? "con alta certeza" : "estoy seguro de que";
    if (confidence >= 0.75) return formal ? "muy probablemente" : "creo que";
    if (confidence >= 0.55) return formal ? "probablemente" : "diría que";
    if (confidence >= 0.35) return formal ? "posiblemente" : "quizá";
    if (confidence >= 0.15) return formal ? "con baja confianza" : "no estoy seguro, pero";
    return formal ? "sin evidencia suficiente" : "no lo sé, aunque podría ser que";
}

std::string LanguageGenerator::realize_inference(const Inference& inference,
                                                 const GenerationOptions& options) const {
    std::ostringstream out;

    const Concept* conclusion = store_.find(inference.conclusion);
    const std::string target = conclusion ? conclusion->name() : "algo desconocido";

    switch (inference.mode) {
        case Inference::Mode::Deductive:
            out << "por deducción, " << target;
            break;
        case Inference::Mode::Inductive:
            out << "por generalización, " << target;
            break;
        case Inference::Mode::Abductive:
            out << "la mejor explicación es " << target;
            break;
        case Inference::Mode::Analogical:
            out << "por analogía, " << target;
            break;
        case Inference::Mode::Causal:
            out << "causalmente se sigue " << target;
            break;
        case Inference::Mode::Probabilistic:
            out << "probabilísticamente, " << target;
            break;
    }

    if (options.explain && !inference.explanation.empty()) {
        out << " (" << inference.explanation << ")";
    }
    if (options.expressUncertainty) {
        out << ", " << hedge(inference.confidence, options.register_ == "formal");
    }
    out << ".";
    return out.str();
}

std::string LanguageGenerator::realize_frame(const SemanticFrame& frame,
                                             const GenerationOptions& options) const {
    std::ostringstream out;

    auto name_of = [&](ConceptId id) -> std::string {
        const Concept* c = store_.find(id);
        return c ? c->name() : "?";
    };

    if (frame.agent) out << name_of(*frame.agent) << " ";
    if (frame.predicate) out << name_of(*frame.predicate) << " ";
    if (frame.patient) out << name_of(*frame.patient);
    if (frame.negated) out << " (negado)";

    std::string text = out.str();
    if (text.empty()) text = "no pude extraer una estructura de la frase";

    if (options.expressUncertainty && frame.intentConfidence < 0.6) {
        text += " [interpretación incierta]";
    }
    return text;
}

std::string LanguageGenerator::realize(const Thought& thought,
                                       const GenerationOptions& options) const {
    std::ostringstream out;

    if (thought.inferences.empty() && thought.verdicts.empty()) {
        out << "No tengo conocimiento suficiente para responder a eso.";
        if (!thought.concepts.empty()) {
            const Concept* c = store_.find(thought.concepts.front());
            if (c) out << " Sé que existe " << c->name() << ", pero no tengo relaciones al respecto.";
        }
        return out.str();
    }

    // Main conclusion.
    if (!thought.inferences.empty()) {
        const auto& top = thought.inferences.front();
        const Concept* conclusion = store_.find(top.conclusion);

        if (options.expressUncertainty) {
            out << hedge(thought.confidence, options.register_ == "formal") << " ";
        }
        out << (conclusion ? conclusion->name() : "eso");

        if (!options.concise && !top.explanation.empty()) {
            out << ", porque " << top.explanation;
        }
        out << ".";

        // Supporting inferences.
        if (!options.concise && thought.inferences.size() > 1) {
            out << " Además";
            std::size_t shown = 0;
            for (std::size_t i = 1; i < thought.inferences.size() && shown < 2; ++i) {
                const Concept* c = store_.find(thought.inferences[i].conclusion);
                if (!c) continue;
                out << (shown == 0 ? ": " : " y ") << c->name();
                ++shown;
            }
            out << ".";
        }
    } else {
        out << thought.content;
    }

    // Uncertainty about rejected intuitions.
    if (options.expressUncertainty) {
        std::size_t rejected = 0;
        for (const auto& v : thought.verdicts) {
            if (v.status == Verdict::Status::Rejected) ++rejected;
        }
        if (rejected > 0) {
            out << " Descarté " << rejected
                << (rejected == 1 ? " posibilidad" : " posibilidades")
                << " que no se sostenían.";
        }
    }

    if (thought.contested) {
        out << " Hay lecturas en conflicto sobre esto.";
    }

    std::string text = out.str();
    // Rough token budget: truncate at a sentence boundary.
    const std::size_t maxTokens =
        options.maxTokens ? options.maxTokens
                          : static_cast<std::size_t>(config_.get_int("language.max_sentence_tokens", 40));
    std::size_t words = 1;
    for (char c : text) {
        if (c == ' ') ++words;
    }
    if (words > maxTokens) {
        auto pos = text.find('.');
        if (pos != std::string::npos) text = text.substr(0, pos + 1);
    }
    return text;
}

}  // namespace nexus
