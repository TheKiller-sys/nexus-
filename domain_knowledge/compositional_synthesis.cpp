#include "domain_knowledge/compositional_synthesis.hpp"

#include "infrastructure/log.hpp"

#include <algorithm>
#include <sstream>

namespace nexus::domain {
namespace {

// Sustituye <slot> por su valor. Los slots sin valor se dejan visibles para que
// el llamante sepa que el fragmento quedó incompleto en vez de inventar relleno.
std::string fill_slots(const std::string& pattern,
                       const std::vector<std::pair<std::string, std::string>>& values,
                       std::vector<std::string>& unfilled) {
    std::string out = pattern;
    std::size_t open = out.find('<');
    while (open != std::string::npos) {
        const std::size_t close = out.find('>', open);
        if (close == std::string::npos) break;
        const std::string slot = out.substr(open + 1, close - open - 1);

        std::string value;
        bool found = false;
        for (const auto& [name, val] : values) {
            if (name == slot) {
                value = val;
                found = true;
                break;
            }
        }
        if (!found || value.empty()) {
            unfilled.push_back(slot);
            value = "<" + slot + ">";
        }
        out.replace(open, close - open + 1, value);
        open = out.find('<', open + value.size());
    }
    return out;
}

// Huella de un fragmento en el código: su patrón sin slots. Sirve para saber si
// un fragmento llegó al programa final y para localizarlo al reparar.
std::string fragment_fingerprint(const IRFragment& f) {
    std::string out = f.pattern;
    std::size_t open = out.find('<');
    while (open != std::string::npos) {
        const std::size_t close = out.find('>', open);
        if (close == std::string::npos) break;
        out.erase(open, close - open + 1);
        open = out.find('<', open);
    }
    // Normaliza espacios para que la huella no dependa del formato.
    std::string normalized;
    bool prev_space = false;
    for (char c : out) {
        const bool is_space = (c == ' ' || c == '\t' || c == '\n');
        if (is_space) {
            if (!prev_space) normalized.push_back(' ');
            prev_space = true;
        } else {
            normalized.push_back(c);
            prev_space = false;
        }
    }
    return normalized;
}

bool contains_fingerprint(const std::string& code, const std::string& fingerprint) {
    if (fingerprint.empty()) return false;
    return code.find(fingerprint) != std::string::npos;
}

}  // namespace

CompositionalSynthesisEngine::CompositionalSynthesisEngine(Config config)
    : config_(std::move(config)) {}

bool CompositionalSynthesisEngine::register_fragment(IRFragment fragment) {
    if (fragment.id.empty() || fragment.pattern.empty()) return false;

    // Todo slot declarado tiene que aparecer en el patrón; si no, el fragmento
    // promete un hueco que nunca rellenará.
    for (const auto& slot : fragment.slots) {
        if (fragment.pattern.find("<" + slot + ">") == std::string::npos) return false;
    }
    // Y todo hueco del patrón tiene que estar declarado; si no, quedaría un
    // slot fantasma imposible de rellenar desde el plan.
    std::size_t open = fragment.pattern.find('<');
    while (open != std::string::npos) {
        const std::size_t close = fragment.pattern.find('>', open);
        if (close == std::string::npos) return false;
        const std::string slot = fragment.pattern.substr(open + 1, close - open - 1);
        if (std::find(fragment.slots.begin(), fragment.slots.end(), slot) == fragment.slots.end()) {
            return false;
        }
        open = fragment.pattern.find('<', close);
    }

    for (const auto& existing : fragments_) {
        if (existing.id == fragment.id) return false;
    }
    fragments_.push_back(std::move(fragment));
    return true;
}

std::vector<const IRFragment*> CompositionalSynthesisEngine::fragments_of(
    const std::string& semantic) const {
    std::vector<const IRFragment*> out;
    for (const auto& f : fragments_) {
        if (f.semantic == semantic) out.push_back(&f);
    }
    return out;
}

IRFragment CompositionalSynthesisEngine::instantiate(
    const IRFragment& fragment, const std::vector<std::pair<std::string, std::string>>& values,
    std::vector<std::string>& unfilled) const {
    IRFragment copy = fragment;
    copy.pattern = fill_slots(fragment.pattern, values, unfilled);
    return copy;
}

SynthesisResult CompositionalSynthesisEngine::compose(
    const std::string& language,
    const std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>>& plan)
    const {
    SynthesisResult result;
    result.language = language;

    if (plan.empty()) {
        result.reason = "plan de composicion vacio";
        return result;
    }

    // Salidas acumuladas: es lo que cubre las precondiciones de los fragmentos
    // siguientes. Componer es encadenar contratos, no concatenar texto.
    std::vector<std::string> available;
    std::ostringstream code;
    std::size_t line_no = 0;

    for (const auto& [fragment_id, values] : plan) {
        const IRFragment* fragment = nullptr;
        for (const auto& f : fragments_) {
            if (f.id == fragment_id) {
                fragment = &f;
                break;
            }
        }
        if (fragment == nullptr) {
            result.reason = "fragmento desconocido: " + fragment_id;
            return result;
        }

        for (const auto& pre : fragment->preconditions) {
            if (std::find(available.begin(), available.end(), pre) == available.end()) {
                // Precondición no cubierta: el plan está mal ordenado. Se
                // rechaza en vez de generar código que asume algo que no existe.
                result.reason = "fragmento " + fragment_id + " requiere '" + pre +
                                "' que ningun fragmento anterior produce";
                return result;
            }
        }

        std::vector<std::string> unfilled;
        const IRFragment filled = instantiate(*fragment, values, unfilled);
        for (const auto& slot : unfilled) {
            result.unfilled.push_back(fragment_id + "." + slot);
        }

        // Cada fragmento puede ocupar varias líneas; se traza línea a línea.
        std::istringstream lines(filled.pattern);
        std::string line;
        bool first = true;
        while (std::getline(lines, line)) {
            if (!first) code << '\n';
            first = false;
            code << line;
            ++line_no;
            result.lines.push_back(TracedLine{line, fragment->id, "", line_no});
        }
        if (first) {
            // Patrón sin saltos: una sola línea.
            ++line_no;
            result.lines.push_back(TracedLine{filled.pattern, fragment->id, "", line_no});
        }

        for (const auto& out : fragment->outputs) available.push_back(out);
        result.fragments_used.push_back(fragment->id);
    }

    result.code = code.str();
    result.ok = true;

    // Confianza: media de los fragmentos, penalizada por cada hueco sin rellenar.
    double sum = 0.0;
    for (const auto& id : result.fragments_used) {
        for (const auto& f : fragments_) {
            if (f.id == id) {
                sum += f.confidence;
                break;
            }
        }
    }
    result.confidence = result.fragments_used.empty()
                            ? 0.0
                            : sum / static_cast<double>(result.fragments_used.size());
    if (!result.unfilled.empty()) {
        result.confidence *= 0.6;
        result.reason = "slots sin rellenar: " + std::to_string(result.unfilled.size());
    }

    // §6.2: sin verificación no hay síntesis. Si el lenguaje tiene adaptador y
    // el código no verifica, el resultado no es aceptable.
    if (const auto verified = verify(language, result.code); verified.has_value() && !*verified) {
        result.ok = false;
        result.reason = "el codigo generado no verifica sintacticamente en " + language;
        result.confidence *= 0.5;
    }
    return result;
}

SynthesisResult CompositionalSynthesisEngine::synthesize_from_grammar(
    const std::string& language, const Grammar& grammar, const std::string& intent,
    const std::vector<std::pair<std::string, std::string>>& values) const {
    SynthesisResult result;
    result.language = language;

    const DerivedProgram derived = GrammarDeriver::derive(grammar, intent, values);
    if (!derived.ok) {
        result.reason = "derivacion fallida: " + derived.reason;
        return result;
    }

    result.code = derived.code;
    result.confidence = derived.confidence;
    result.unfilled = derived.unfilled_slots;
    result.fragments_used = derived.productions_used;

    // Trazabilidad: cada producción usada se asocia a las líneas que produce.
    // Sin gramática por línea no se puede afinar más, así que se marca la
    // producción raíz en la primera línea y el resto queda con su id.
    std::size_t line_no = 0;
    std::istringstream lines(derived.code);
    std::string line;
    std::size_t idx = 0;
    while (std::getline(lines, line)) {
        ++line_no;
        const std::string rule = idx < derived.productions_used.size() ? derived.productions_used[idx]
                                                                      : "grammar:" + grammar.name;
        result.lines.push_back(TracedLine{line, "", rule, line_no});
        ++idx;
    }

    if (const auto verified = verify(language, result.code); verified.has_value() && !*verified) {
        result.reason = "el codigo derivado no verifica sintacticamente en " + language;
        result.confidence *= 0.5;
        return result;
    }

    result.ok = true;
    return result;
}

std::optional<bool> CompositionalSynthesisEngine::verify(const std::string& language,
                                                         const std::string& code) const {
    // El adaptador decide. Si el lenguaje no tiene adaptador, no se puede
    // afirmar nada: se devuelve nullopt en vez de un falso positivo.
    if (language == "python") return PythonAdapter().validate_syntax(code);
    if (language == "cpp" || language == "c++") return CppAdapter().validate_syntax(code);
    if (language == "javascript" || language == "typescript" || language == "js" ||
        language == "ts") {
        return JavaScriptAdapter().validate_syntax(code);
    }
    return std::nullopt;
}

SynthesisResult CompositionalSynthesisEngine::repair(const SynthesisResult& failed,
                                                     int max_attempts) const {
    SynthesisResult current = failed;
    if (current.ok) return current;

    for (int attempt = 0; attempt < max_attempts; ++attempt) {
        // Localiza el fragmento cuya huella no aparece en el código generado.
        // Ese es el culpable: se generó pero no llegó al texto final.
        std::string culprit;
        for (const auto& id : current.fragments_used) {
            const IRFragment* fragment = nullptr;
            for (const auto& f : fragments_) {
                if (f.id == id) {
                    fragment = &f;
                    break;
                }
            }
            if (fragment == nullptr) continue;
            if (!contains_fingerprint(current.code, fragment_fingerprint(*fragment))) {
                culprit = id;
                break;
            }
        }
        if (culprit.empty()) {
            current.reason = "no se pudo localizar el fragmento culpable";
            return current;
        }

        // Busca un alternativo del mismo semantic que no se haya usado ya.
        const IRFragment* original = nullptr;
        for (const auto& f : fragments_) {
            if (f.id == culprit) {
                original = &f;
                break;
            }
        }
        if (original == nullptr) {
            current.reason = "fragmento culpable no registrado: " + culprit;
            return current;
        }

        const IRFragment* alternative = nullptr;
        for (const auto& f : fragments_) {
            if (f.semantic != original->semantic || f.id == culprit) continue;
            if (std::find(current.fragments_used.begin(), current.fragments_used.end(), f.id) !=
                current.fragments_used.end()) {
                continue;
            }
            alternative = &f;
            break;
        }
        if (alternative == nullptr) {
            current.reason = "sin fragmento alternativo para " + culprit;
            return current;
        }

        // Sustituye el fragmento en el código y re-verifica.
        std::string patched = current.code;
        const std::string old_fp = fragment_fingerprint(*original);
        if (!old_fp.empty() && patched.find(old_fp) != std::string::npos) {
            patched.replace(patched.find(old_fp), old_fp.size(),
                            fragment_fingerprint(*alternative));
        } else {
            patched += "\n" + alternative->pattern;
        }

        ++current.repair_attempts;
        if (const auto verified = verify(current.language, patched);
            verified.has_value() && *verified) {
            current.code = patched;
            current.ok = true;
            current.reason = "reparado sustituyendo " + culprit + " por " + alternative->id;
            current.fragments_used.push_back(alternative->id);
            current.confidence = std::min(1.0, current.confidence + 0.1);
            for (auto& line : current.lines) {
                if (line.fragment_id == culprit) line.fragment_id = alternative->id;
            }
            log_info("compositional_synthesis",
                     "reparacion " + culprit + " -> " + alternative->id + " en intento " +
                         std::to_string(current.repair_attempts));
            return current;
        }
        current.code = patched;
    }

    current.reason = "reparacion agotada sin exito";
    return current;
}

}  // namespace nexus::domain
