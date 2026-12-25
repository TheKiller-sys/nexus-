#include "domain_knowledge/intent_mapper.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace nexus::domain {

namespace {

std::vector<std::string> split_tokens(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char ch : s) {
        unsigned char u = static_cast<unsigned char>(ch);
        if (std::isalnum(u)) {
            cur.push_back(static_cast<char>(std::tolower(u)));
        } else if (!cur.empty()) {
            out.push_back(cur);
            cur.clear();
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

}  // namespace

void IntentMapping::recompute_confidence() {
    // Shrinkage: con 0 aciertos parte de 0.5; converge a 1.0 con soporte alto.
    const double total = static_cast<double>(support + refutations);
    const double ratio = support + 1.0;
    const double denom = total + 2.0;
    confidence = (ratio / denom) * (total / (total + 1.0)) +
                 0.5 * (1.0 / (total + 1.0));
    if (confidence < 0.0) confidence = 0.0;
    if (confidence > 1.0) confidence = 1.0;
}

std::string IntentMapper::normalize(const std::string& s) {
    auto toks = split_tokens(s);
    std::string out;
    for (std::size_t i = 0; i < toks.size(); ++i) {
        if (i) out.push_back(' ');
        out += toks[i];
    }
    return out;
}

std::size_t IntentMapper::token_overlap(const std::string& a, const std::string& b) {
    auto ta = split_tokens(a);
    auto tb = split_tokens(b);
    std::size_t hits = 0;
    for (const auto& x : ta) {
        for (const auto& y : tb) {
            if (x == y) {
                ++hits;
                break;
            }
        }
    }
    return hits;
}

void IntentMapper::add_mapping(const IntentMapping& m) {
    for (auto& existing : mappings_) {
        if (existing.intent_key == m.intent_key &&
            existing.competence == m.competence &&
            existing.language == m.language) {
            // Fusiona: añade patrones nuevos sin duplicar.
            for (const auto& pid : m.pattern_ids) {
                if (std::find(existing.pattern_ids.begin(), existing.pattern_ids.end(), pid) ==
                    existing.pattern_ids.end()) {
                    existing.pattern_ids.push_back(pid);
                }
            }
            existing.support += m.support;
            existing.refutations += m.refutations;
            existing.recompute_confidence();
            return;
        }
    }
    IntentMapping copy = m;
    copy.recompute_confidence();
    mappings_.push_back(copy);
}

std::vector<IntentMapping> IntentMapper::lookup(const std::string& intent_key,
                                                Competence competence,
                                                const std::string& language) const {
    std::vector<IntentMapping> scored;
    for (const auto& m : mappings_) {
        if (m.competence != competence) continue;
        if (!language.empty() && !m.language.empty() && m.language != language) continue;
        std::size_t overlap = token_overlap(intent_key, m.intent_key);
        if (overlap == 0 && normalize(intent_key) != normalize(m.intent_key)) continue;
        IntentMapping copy = m;
        // La confianza efectiva pondera por solapamiento de tokens.
        const double overlap_bonus =
            static_cast<double>(overlap) * 0.1;
        copy.confidence = std::min(1.0, copy.confidence + overlap_bonus);
        scored.push_back(copy);
    }
    std::sort(scored.begin(), scored.end(),
              [](const IntentMapping& a, const IntentMapping& b) {
                  return a.confidence > b.confidence;
              });
    return scored;
}

void IntentMapper::register_success(const std::string& intent_key,
                                    const std::string& pattern_id) {
    for (auto& m : mappings_) {
        if (m.intent_key != intent_key) continue;
        if (std::find(m.pattern_ids.begin(), m.pattern_ids.end(), pattern_id) ==
            m.pattern_ids.end()) {
            continue;
        }
        m.support += 1;
        m.recompute_confidence();
    }
}

void IntentMapper::register_failure(const std::string& intent_key,
                                    const std::string& pattern_id) {
    for (auto& m : mappings_) {
        if (m.intent_key != intent_key) continue;
        if (std::find(m.pattern_ids.begin(), m.pattern_ids.end(), pattern_id) ==
            m.pattern_ids.end()) {
            continue;
        }
        m.refutations += 1;
        m.recompute_confidence();
    }
}

IntentMapper IntentMapper::with_seeds() {
    IntentMapper m;

    auto add = [&m](const std::string& key, Competence c, const std::string& lang,
                    std::vector<std::string> patterns) {
        IntentMapping im;
        im.intent_key = key;
        im.competence = c;
        im.language = lang;
        im.pattern_ids = std::move(patterns);
        im.support = 3;
        im.refutations = 0;
        im.recompute_confidence();
        m.add_mapping(im);
    };

    // TSX / React
    add("crear componente", Competence::Abstract, "tsx",
        {"react_client_component", "react_server_component"});
    add("crear hook", Competence::Abstract, "tsx", {"react_hook"});
    add("crear ruta api", Competence::Communicate, "ts",
        {"next_route_handler"});
    add("llamar api", Competence::Communicate, "ts", {"fetch_call"});
    add("validar datos", Competence::Verify, "ts", {"zod_schema"});
    add("estado global", Competence::Organize, "ts", {"zustand_store"});
    add("declarar tipo", Competence::Declare, "ts", {"ts_interface", "ts_type_alias"});
    add("iterar", Competence::Control, "ts", {"for_loop", "while_loop"});
    add("condicional", Competence::Control, "ts", {"if_else"});
    add("manejar error", Competence::Verify, "ts", {"try_catch"});
    add("importar", Competence::Organize, "ts", {"import_statement"});

    // C++
    add("crear clase", Competence::Abstract, "cpp", {"cpp_class"});
    add("iterar", Competence::Control, "cpp", {"cpp_range_for", "for_loop"});
    add("gestionar memoria", Competence::Optimize, "cpp", {"cpp_smart_pointer"});
    add("usar contenedor", Competence::Organize, "cpp", {"cpp_vector"});
    add("crear plantilla", Competence::Abstract, "cpp", {"cpp_template"});

    // Python
    add("crear funcion", Competence::Abstract, "py", {"py_function"});
    add("crear clase", Competence::Abstract, "py", {"py_class"});
    add("funcion asincrona", Competence::Concurrent, "py", {"py_async_function"});
    add("decorador", Competence::Abstract, "py", {"py_decorator"});

    return m;
}

}  // namespace nexus::domain
