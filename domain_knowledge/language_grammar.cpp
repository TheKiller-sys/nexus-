#include "domain_knowledge/language_grammar.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <sstream>


namespace nexus::domain {

namespace {

std::string lower(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) {
            out.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    out.push_back(cur);
    return out;
}

std::string trim(const std::string& s) {
    std::size_t a = 0;
    std::size_t b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

// Extrae los no-terminales de un rhs: todo lo que va entre < y >.
std::vector<std::string> extract_slots(const std::string& rhs) {
    std::vector<std::string> slots;
    std::size_t pos = 0;
    while ((pos = rhs.find('<', pos)) != std::string::npos) {
        const std::size_t end = rhs.find('>', pos + 1);
        if (end == std::string::npos) break;
        slots.push_back(rhs.substr(pos + 1, end - pos - 1));
        pos = end + 1;
    }
    return slots;
}

std::string replace_all(std::string s, const std::string& from, const std::string& to) {
    if (from.empty()) return s;
    std::size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

/// Puntúa cuántos tokens comparte `b` con `a`. Se usa para desempatar
/// producciones con el mismo número de triggers casados.
std::size_t token_overlap(const std::string& a, const std::string& b) {
    const auto ta = split(lower(a), ' ');
    const auto tb = split(lower(b), ' ');
    std::size_t n = 0;
    for (const auto& x : ta) {
        if (x.empty()) continue;
        for (const auto& y : tb) {
            if (x == y) {
                ++n;
                break;
            }
        }
    }
    return n;
}

}  // namespace

// ---------------------------------------------------------------------------
// Grammar
// ---------------------------------------------------------------------------

const GrammarProduction* Grammar::find(const std::string& id) const {
    for (const auto& p : productions) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

std::vector<GrammarProduction> Grammar::match(const std::string& intent) const {
    std::vector<std::pair<std::size_t, const GrammarProduction*>> scored;
    const std::string li = lower(intent);

    for (const auto& p : productions) {
        std::size_t score = 0;
        // Coincidencia por semantic exacto dentro de la intención.
        if (!p.semantic.empty() && li.find(p.semantic) != std::string::npos) score += 3;
        // Coincidencia por trigger. Un trigger que abre la intención vale mucho
        // más que uno que aparece enterrado: "repeat 4 { let n = ... }" empieza
        // con repeat, así que la producción loop debe ganar a la de binding.
        for (const auto& t : p.triggers) {
            if (t.empty()) continue;
            const std::string lt = lower(t);
            if (li.rfind(lt, 0) == 0) {
                score += 10;  // trigger inicial
            } else if (li.find(lt) != std::string::npos) {
                score += 2;
            }
        }
        // Coincidencia por id.
        if (li.find(lower(p.id)) != std::string::npos) score += 2;
        // Desempate fino: solapamiento de tokens con la intención completa.
        score += token_overlap(li, p.rhs) / 4;
        if (score > 0) scored.emplace_back(score, &p);
    }


    // Desempate: a igual score gana la producción estructuralmente más
    // específica (más slots), y si aún empatan, la que tenga más triggers.
    // Sin esto, "si ... imprimir ... si no imprimir ..." elegía `print` en vez
    // de `if` porque ambas casaban el mismo número de triggers.
    std::stable_sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) {
        if (a.first != b.first) return a.first > b.first;
        if (a.second->slots.size() != b.second->slots.size()) {
            return a.second->slots.size() > b.second->slots.size();
        }
        return a.second->triggers.size() > b.second->triggers.size();
    });

    std::vector<GrammarProduction> out;
    out.reserve(scored.size());
    for (const auto& s : scored) out.push_back(*s.second);
    return out;
}

// ---------------------------------------------------------------------------
// GrammarParser
// ---------------------------------------------------------------------------

Grammar GrammarParser::parse(const std::string& name, const std::string& text) {
    Grammar g;
    g.name = name;

    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        const std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;

        const auto parts = split(t, '|');
        if (parts.size() < 4) continue;

        GrammarProduction p;
        p.id = trim(parts[0]);
        p.lhs = trim(parts[1]);
        p.rhs = trim(parts[2]);
        p.semantic = trim(parts[3]);
        if (parts.size() >= 5) {
            for (const auto& trig : split(parts[4], ',')) {
                const std::string tt = trim(trig);
                if (!tt.empty()) p.triggers.push_back(tt);
            }
        }
        p.slots = extract_slots(p.rhs);
        p.support = 1;
        p.confidence = 0.7;  // enseñado explícitamente: confianza media-alta
        if (p.id.empty() || p.rhs.empty()) continue;
        g.productions.push_back(std::move(p));
    }

    // Terminales: todo token literal que aparezca en los rhs y no sea no-terminal.
    for (const auto& p : g.productions) {
        std::string stripped = p.rhs;
        std::size_t pos = 0;
        while ((pos = stripped.find('<', pos)) != std::string::npos) {
            const std::size_t end = stripped.find('>', pos + 1);
            if (end == std::string::npos) break;
            stripped.erase(pos, end - pos + 1);
        }
        for (const auto& tok : split(stripped, ' ')) {
            const std::string tt = trim(tok);
            if (tt.empty()) continue;
            if (std::find(g.terminals.begin(), g.terminals.end(), tt) == g.terminals.end()) {
                g.terminals.push_back(tt);
            }
        }
    }
    return g;
}

// ---------------------------------------------------------------------------
// GrammarDeriver
// ---------------------------------------------------------------------------
DerivedProgram GrammarDeriver::expand(
    const Grammar& g, const GrammarProduction& p, const std::string& intent,
    const std::vector<std::pair<std::string, std::string>>& values) {
    DerivedProgram out;
    out.productions_used.push_back(p.id);


    std::string code = p.rhs;
    double conf = p.confidence;

    // Optional clause pruning. The `if` production carries an `else` branch in
    // its rhs, but an intent without "else" must not emit one: the grammar
    // describes what CAN appear, the intent decides what DOES. Drop the
    // optional tail when the intent does not contain the keyword.
    if (lower(intent).find("else") == std::string::npos &&
        lower(intent).find("si no") == std::string::npos) {
        const auto else_at = lower(code).find("else");
        if (else_at != std::string::npos) {
            code = code.substr(0, else_at);
            while (!code.empty() && (code.back() == ' ' || code.back() == '\t')) {
                code.pop_back();
            }
        }
    }


    // Extract slot values from the intent itself. The intent is written in the
    // target language's surface form ("print 2 + 3 * 4"): strip the production's
    // trigger word and what remains is the slot payload. This is how rules
    // become programs without ever showing NEXUS a complete example.
    auto extract_from_intent = [&](const std::string& slot) -> std::string {
        std::string rest = intent;
        // Drop the triggering keyword if the intent starts with it.
        for (const auto& tr : p.triggers) {
            const std::string lt = lower(tr);
            const std::string li = lower(rest);
            if (li.rfind(lt, 0) == 0) {
                rest = rest.substr(tr.size());
                while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t')) {
                    rest.erase(rest.begin());
                }
                break;
            }
        }
        if (slot == "expr") {
            // In a `let` production the expression is what follows '='; in any
            // other production it is everything up to the first block brace.
            if (p.id == "let" || p.rhs.find("let ") != std::string::npos) {
                const size_t eq = rest.find('=');
                if (eq != std::string::npos) {
                    std::string v = rest.substr(eq + 1);
                    while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
                    const size_t brace = v.find('{');
                    if (brace != std::string::npos) v = v.substr(0, brace);
                    while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
                    return v;
                }
            }
            const size_t brace = rest.find('{');
            std::string v = (brace == std::string::npos) ? rest : rest.substr(0, brace);
            while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
            return v;
        }
        if (slot == "cond") {
            const size_t brace = rest.find('{');
            std::string v = (brace == std::string::npos) ? rest : rest.substr(0, brace);
            while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
            return v;
        }

        if (slot == "name") {
            // "let x = 5" -> name is the token before '='.
            const size_t eq = rest.find('=');
            if (eq != std::string::npos) {
                std::string v = rest.substr(0, eq);
                while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
                return v;
            }
            return rest;
        }
        if (slot == "count") {
            const size_t brace = rest.find('{');
            std::string v = (brace == std::string::npos) ? rest : rest.substr(0, brace);
            while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
            return v;
        }
        if (slot == "block") {
            // First {...} group in the intent, with brace balancing: a nested
            // block ("{ repeat 3 { ... } }") must close at its OWN matching
            // brace, not at the first '}' it meets.
            const size_t open = rest.find('{');
            if (open == std::string::npos) return "";
            int depth = 0;
            size_t close = std::string::npos;
            for (size_t k = open; k < rest.size(); ++k) {
                if (rest[k] == '{') ++depth;
                else if (rest[k] == '}') {
                    --depth;
                    if (depth == 0) { close = k; break; }
                }
            }
            if (close == std::string::npos) return "";
            std::string v = rest.substr(open + 1, close - open - 1);
            while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
            while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
            return v;
        }

        return "";
    };

    // Track how many times each slot has been filled, so the second <block> of
    // an if/else gets the second brace group rather than repeating the first.
    std::map<std::string, std::size_t> slot_occurrence;

    for (const auto& slot : p.slots) {
        const std::string token = "<" + slot + ">";
        const std::size_t occurrence = slot_occurrence[slot]++;

        // 1. Valor explícito del frame.
        std::string value;
        bool found = false;
        for (const auto& kv : values) {
            if (lower(kv.first) == lower(slot)) {
                value = kv.second;
                found = true;
                break;
            }
        }

        // 2. Sin valor explícito: extraerlo de la intención.
        if (!found) {
            value = extract_from_intent(slot);
            if (!value.empty()) {
                found = true;
            }
        }

        // 2b. Second occurrence of a repeated slot (e.g. the else <block>):
        // take the next brace group in the intent.
        if (found && slot == "block" && occurrence > 0) {
            std::string rest = intent;
            std::size_t pos = 0;
            std::size_t seen = 0;
            while (true) {
                const size_t open = rest.find('{', pos);
                if (open == std::string::npos) break;
                const size_t close = rest.find('}', open);
                if (close == std::string::npos) break;
                if (seen == occurrence) {
                    std::string v = rest.substr(open + 1, close - open - 1);
                    while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
                    while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
                    value = v;
                    break;
                }
                ++seen;
                pos = close + 1;
            }
        }

        // 3. Sin valor explícito ni extraíble: expandir un no-terminal que sea a
        //    su vez un lhs de alguna producción (recursión controlada, profundidad 1).
        if (!found) {
            for (const auto& sub : g.productions) {
                if (lower(sub.lhs) == lower(slot)) {
                    std::string expanded = sub.rhs;
                    for (const auto& sslot : sub.slots) {
                        const std::string stoken = "<" + sslot + ">";
                        std::string sval;
                        for (const auto& kv : values) {
                            if (lower(kv.first) == lower(sslot)) {
                                sval = kv.second;
                                break;
                            }
                        }
                        if (sval.empty()) sval = "TODO";
                        expanded = replace_all(expanded, stoken, sval);
                    }
                    value = expanded;
                    found = true;
                    out.productions_used.push_back(sub.id);
                    conf *= 0.9;
                    break;
                }
            }
        }

        if (!found) {
            value = "TODO";
            out.unfilled_slots.push_back(slot);
            conf *= 0.6;  // hueco declarado: la confianza baja, no se inventa
        }

        // Replace only the FIRST occurrence of this token: repeated slots
        // (if/else has two <block>) must each get their own value.
        const size_t at = code.find(token);
        if (at != std::string::npos) {
            code.replace(at, token.size(), value);
        }

    }


    out.code = code;
    out.confidence = std::min(0.95, conf);
    out.ok = true;
    return out;
}

DerivedProgram GrammarDeriver::derive(
    const Grammar& g, const std::string& intent,
    const std::vector<std::pair<std::string, std::string>>& values) {
    DerivedProgram out;

    if (!g.valid()) {
        out.reason = "gramática vacía o inválida";
        return out;
    }

    // A multi-line intent is a sequence of statements, each derived from its
    // own production. The grammar is the only source of structure: we are not
    // copying an example, we are expanding rules line by line and joining the
    // results. Single-line intents take the plain path.
    std::vector<std::string> intent_lines;
    {
        std::istringstream in(intent);
        std::string l;
        while (std::getline(in, l)) {
            const std::string t = trim(l);
            if (!t.empty()) intent_lines.push_back(t);
        }
    }

    if (intent_lines.size() > 1) {
        std::ostringstream joined;
        std::vector<std::string> used;
        std::vector<std::string> unfilled;
        double min_conf = 1.0;
        for (std::size_t k = 0; k < intent_lines.size(); ++k) {
            const auto line_matches = g.match(intent_lines[k]);
            if (line_matches.empty()) {
                out.reason = "ninguna producción casa con la sentencia '" +
                             intent_lines[k] + "'";
                return out;
            }
            const GrammarProduction* best = &line_matches.front();
            DerivedProgram part = expand(g, *best, intent_lines[k], values);
            if (!part.ok) {
                out.reason = "no se pudo expandir '" + intent_lines[k] + "'";
                return out;
            }
            if (k) joined << "\n";
            joined << part.code;
            used.push_back(best->id);
            for (const auto& u : part.unfilled_slots) unfilled.push_back(u);
            min_conf = std::min(min_conf, part.confidence);
        }
        out.code = joined.str();
        out.productions_used = used;
        out.unfilled_slots = unfilled;
        out.confidence = std::min(0.95, min_conf);
        out.ok = true;
        out.reason = "derivado por composición de " + std::to_string(used.size()) +
                     " sentencias de gramática '" + g.name + "'";
        return out;
    }

    const auto matches = g.match(intent);
    if (matches.empty()) {
        out.reason = "ninguna producción de la gramática casa con la intención";
        return out;
    }

    // Elegir la producción con más triggers casados; empate -> la primera.
    const GrammarProduction* best = &matches.front();
    out = expand(g, *best, intent, values);

    if (out.ok) {
        out.reason = "derivado desde producción '" + best->id + "' de gramática '" + g.name + "'";
    }
    return out;

}

}  // namespace nexus::domain
