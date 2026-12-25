#include "domain_knowledge/code_synthesizer.hpp"

#include <algorithm>
#include <sstream>

namespace nexus::domain {

namespace {

// Sustituye todas las apariciones de "${NAME}" por su valor.
std::string replace_all(std::string s, const std::string& from, const std::string& to) {
    if (from.empty()) return s;
    std::size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

const char* placeholder_for(const std::string& slot) {
    // Placeholder legible y válido sintácticamente para el lenguaje.
    // Evita dejar "${SLOT}" crudo, que rompe la compilación.
    if (slot == "NAME") return "Component";
    if (slot == "PROPS") return "props";
    if (slot == "BODY") return "// TODO";
    if (slot == "TYPE") return "unknown";
    if (slot == "PARAM") return "arg";
    if (slot == "RETURN") return "void";
    return "TODO";
}

}  // namespace

std::string SlotFiller::fill(
    const std::string& skeleton, const std::vector<std::string>& slots,
    const std::vector<std::pair<std::string, std::string>>& values,
    std::vector<std::string>& unfilled) {
    std::string out = skeleton;
    for (const auto& slot : slots) {
        const std::string token = "${" + slot + "}";
        std::string value;
        bool found = false;
        for (const auto& kv : values) {
            if (kv.first == slot) {
                value = kv.second;
                found = true;
                break;
            }
        }
        if (!found) {
            value = placeholder_for(slot);
            unfilled.push_back(slot);
        }
        out = replace_all(out, token, value);
    }
    return out;
}

CodeSynthesizer::CodeSynthesizer(IntentMapper mapper) : mapper_(std::move(mapper)) {}

GenerationResult CodeSynthesizer::generate(
    const std::string& intent, Competence competence, const std::string& language,
    const std::vector<std::pair<std::string, std::string>>& values,
    const std::vector<CodePattern>& corpus) const {
    GenerationResult result;

    // 1. Buscar mapeos para la intención.
    auto candidates = mapper_.lookup(intent, competence, language);
    if (candidates.empty()) {
        result.reason = "sin mapeo conocido para la intención";
        return result;
    }

    // 2. Recorrer candidatos en orden de confianza; para cada patrón, buscar en
    //    el corpus y rellenar.
    std::vector<GeneratedCode> produced;
    for (const auto& mapping : candidates) {
        for (const auto& pid : mapping.pattern_ids) {
            const CodePattern* found = nullptr;
            for (const auto& p : corpus) {
                if (p.id == pid) {
                    found = &p;
                    break;
                }
            }
            if (!found) continue;

            std::vector<std::string> unfilled;
            std::string code =
                SlotFiller::fill(found->skeleton, found->slots, values, unfilled);

            GeneratedCode g;
            g.code = code;
            g.pattern_id = found->id;
            g.language = found->language;
            g.examples_from = found->examples;
            g.confidence = mapping.confidence * found->quality;
            g.verified = false;
            g.verification_note = "no verificado: sin compilador en este paso";
            for (const auto& u : unfilled) {
                g.warnings.push_back("slot sin rellenar: " + u);
            }
            for (auto c : found->competences) {
                g.applied_concepts.emplace_back(competence_name(c));
            }
            produced.push_back(std::move(g));
        }
    }

    if (produced.empty()) {
        result.reason = "hay mapeo pero el corpus no contiene esos patrones";
        return result;
    }

    std::sort(produced.begin(), produced.end(),
              [](const GeneratedCode& a, const GeneratedCode& b) {
                  return a.confidence > b.confidence;
              });

    result.ok = true;
    result.best = produced.front();
    for (std::size_t i = 1; i < produced.size(); ++i) {
        result.alternatives.push_back(produced[i]);
    }
    return result;
}

std::string CodeSynthesizer::explain(const GeneratedCode& g) {
    std::ostringstream os;
    os << "patrón: " << g.pattern_id << " (" << g.language << ")\n";
    os << "confianza: " << g.confidence << "\n";
    if (!g.examples_from.empty()) {
        os << "origen: " << g.examples_from.front();
        if (g.examples_from.size() > 1) {
            os << " (+" << (g.examples_from.size() - 1) << " más)";
        }
        os << "\n";
    }
    if (!g.applied_concepts.empty()) {
        os << "competencias: ";
        for (std::size_t i = 0; i < g.applied_concepts.size(); ++i) {
            if (i) os << ", ";
            os << g.applied_concepts[i];
        }
        os << "\n";
    }
    if (!g.warnings.empty()) {
        os << "avisos: ";
        for (std::size_t i = 0; i < g.warnings.size(); ++i) {
            if (i) os << "; ";
            os << g.warnings[i];
        }
        os << "\n";
    }
    return os.str();
}

void CodeSynthesizer::feedback(const std::string& intent, const std::string& pattern_id,
                               bool accepted) {
    if (accepted) {
        mapper_.register_success(intent, pattern_id);
    } else {
        mapper_.register_failure(intent, pattern_id);
    }
}

}  // namespace nexus::domain
