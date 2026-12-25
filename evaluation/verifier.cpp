#include "evaluation/verifier.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

#include "evaluation/aetherlang.hpp"

namespace nexus::evaluation {
namespace {

std::string trim(const std::string& s) {
    size_t b = 0;
    size_t e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) {
            out.push_back(trim(cur));
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    out.push_back(trim(cur));
    return out;
}

/// Parses "key=value;key=value" into a flat map (last wins).
std::vector<std::pair<std::string, std::string>> parse_pairs(const std::string& spec) {
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto& part : split(spec, ';')) {
        if (part.empty()) continue;
        const auto eq = part.find('=');
        if (eq == std::string::npos) continue;
        out.emplace_back(trim(part.substr(0, eq)), trim(part.substr(eq + 1)));
    }
    return out;
}

std::string lookup(const std::vector<std::pair<std::string, std::string>>& pairs,
                   const std::string& key) {
    for (const auto& [k, v] : pairs) {
        if (k == key) return v;
    }
    return {};
}

double to_double(const std::string& s, double fallback = -1.0) {
    try {
        return std::stod(s);
    } catch (...) {
        return fallback;
    }
}

size_t to_size(const std::string& s, size_t fallback = 0) {
    try {
        return static_cast<size_t>(std::stoul(s));
    } catch (...) {
        return fallback;
    }
}

}  // namespace

// ---------------------------------------------------------------------------
// VerificationResult
// ---------------------------------------------------------------------------

VerificationResult VerificationResult::pass(std::string why) {
    VerificationResult r;
    r.valid = true;
    r.reason = std::move(why);
    return r;
}

VerificationResult VerificationResult::fail(std::string why,
                                            std::vector<std::string> violations) {
    VerificationResult r;
    r.valid = false;
    r.reason = std::move(why);
    r.violations = std::move(violations);
    return r;
}

// ---------------------------------------------------------------------------
// SyntaxVerifier
//
// Structural analysis. Walks the artifact once, tracking:
//   - delimiter nesting for (), [], {}
//   - string literals (single, double, backtick)
//   - line and block comments
// Reports the first structural fault found. This is not a full parser: it is
// a fault detector tuned to the mistakes a synthesizer makes.
// ---------------------------------------------------------------------------

VerificationResult SyntaxVerifier::verify(const std::string& artifact,
                                          const std::string& /*spec*/) const {
    std::vector<std::string> violations;

    std::vector<char> stack;
    bool in_string = false;
    char string_delim = '\0';
    bool in_line_comment = false;
    bool in_block_comment = false;
    bool escaped = false;
    size_t line = 1;

    for (size_t i = 0; i < artifact.size(); ++i) {
        const char c = artifact[i];
        const char next = (i + 1 < artifact.size()) ? artifact[i + 1] : '\0';

        if (c == '\n') {
            ++line;
            in_line_comment = false;
            escaped = false;
            continue;
        }

        if (in_line_comment) continue;

        if (in_block_comment) {
            if (c == '*' && next == '/') {
                in_block_comment = false;
                ++i;
            }
            continue;
        }

        if (in_string) {
            if (escaped) {
                escaped = false;
                continue;
            }
            if (c == '\\') {
                escaped = true;
                continue;
            }
            if (c == string_delim) {
                in_string = false;
            }
            continue;
        }

        if (c == '/' && next == '/') {
            in_line_comment = true;
            ++i;
            continue;
        }
        if (c == '/' && next == '*') {
            in_block_comment = true;
            ++i;
            continue;
        }

        if (c == '"' || c == '\'' || c == '`') {
            in_string = true;
            string_delim = c;
            continue;
        }

        if (c == '(' || c == '[' || c == '{') {
            stack.push_back(c);
            continue;
        }

        if (c == ')' || c == ']' || c == '}') {
            const char want = (c == ')') ? '(' : (c == ']') ? '[' : '{';
            if (stack.empty()) {
                violations.push_back("line " + std::to_string(line) +
                                     ": closing '" + std::string(1, c) +
                                     "' without matching opener");
            } else if (stack.back() != want) {
                violations.push_back("line " + std::to_string(line) +
                                     ": closing '" + std::string(1, c) +
                                     "' but innermost opener is '" +
                                     std::string(1, stack.back()) + "'");
                stack.pop_back();
            } else {
                stack.pop_back();
            }
        }
    }

    if (in_string) {
        violations.push_back("unterminated string literal opened with '" +
                             std::string(1, string_delim) + "'");
    }
    if (in_block_comment) {
        violations.push_back("unterminated block comment");
    }
    for (char open : stack) {
        violations.push_back(std::string("unclosed delimiter '") +
                             std::string(1, open) + "'");
    }

    if (!violations.empty()) {
        return VerificationResult::fail("structural fault detected", violations);
    }
    return VerificationResult::pass("delimiters, strings and comments balanced");
}

// ---------------------------------------------------------------------------
// RuleVerifier
//
// Spec lines: "a,b=>c"  (facts / antecedents => consequent)
// Artifact:   the claimed conclusion, e.g. "c"
// Verifies:   the conclusion appears as a consequent whose antecedents are
//             all present in the spec, OR is itself a stated fact.
//             Rejects conclusions not derivable from the spec.
// ---------------------------------------------------------------------------

VerificationResult RuleVerifier::verify(const std::string& artifact,
                                        const std::string& spec) const {
    const std::string claimed = trim(artifact);
    if (claimed.empty()) {
        return VerificationResult::fail("empty conclusion");
    }

    std::vector<std::string> facts;
    std::vector<std::pair<std::vector<std::string>, std::string>> rules;

    std::istringstream in(spec);
    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;

        const auto arrow = line.find("=>");
        if (arrow == std::string::npos) {
            facts.push_back(line);
            continue;
        }
        const std::string lhs = line.substr(0, arrow);
        const std::string rhs = trim(line.substr(arrow + 2));
        rules.emplace_back(split(lhs, ','), rhs);
    }

    if (std::find(facts.begin(), facts.end(), claimed) != facts.end()) {
        return VerificationResult::pass("conclusion is a stated fact");
    }

    for (const auto& [antecedents, consequent] : rules) {
        if (consequent != claimed) continue;
        bool all_present = true;
        std::vector<std::string> missing;
        for (const auto& a : antecedents) {
            if (a.empty()) continue;
            if (std::find(facts.begin(), facts.end(), a) == facts.end()) {
                all_present = false;
                missing.push_back(a);
            }
        }
        if (all_present) {
            return VerificationResult::pass("modus ponens from stated facts");
        }
        return VerificationResult::fail(
            "antecedents not satisfied for rule leading to '" + claimed + "'",
            missing);
    }

    return VerificationResult::fail(
        "conclusion '" + claimed + "' is not derivable from the spec");
}

// ---------------------------------------------------------------------------
// SchemaVerifier
//
// Artifact format: "slot=value" per line.
// Spec: comma separated required slot names.
// ---------------------------------------------------------------------------

VerificationResult SchemaVerifier::verify(const std::string& artifact,
                                          const std::string& spec) const {
    std::vector<std::string> required = split(spec, ',');
    required.erase(std::remove_if(required.begin(), required.end(),
                                  [](const std::string& s) { return s.empty(); }),
                   required.end());

    std::vector<std::pair<std::string, std::string>> slots;
    std::istringstream in(artifact);
    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty()) continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        slots.emplace_back(trim(line.substr(0, eq)), trim(line.substr(eq + 1)));
    }

    std::vector<std::string> violations;
    for (const auto& req : required) {
        const std::string value = lookup(slots, req);
        if (value.empty()) {
            violations.push_back("missing or empty required slot '" + req + "'");
        }
    }

    if (!violations.empty()) {
        return VerificationResult::fail("schema incomplete", violations);
    }
    return VerificationResult::pass("all required slots present and non-empty");
}

// ---------------------------------------------------------------------------
// ProjectionVerifier
// ---------------------------------------------------------------------------

VerificationResult ProjectionVerifier::verify(const std::string& artifact,
                                              const std::string& spec) const {
    const auto pairs = parse_pairs(spec);
    const double source_conf = to_double(lookup(pairs, "source_confidence"));
    const double proj_conf = to_double(lookup(pairs, "projection_confidence"));
    const size_t differences = to_size(lookup(pairs, "differences"));
    const std::string target = lookup(pairs, "target");

    std::vector<std::string> violations;

    if (source_conf < 0.0 || proj_conf < 0.0) {
        return VerificationResult::fail(
            "spec must provide source_confidence and projection_confidence");
    }

    if (proj_conf >= source_conf) {
        violations.push_back(
            "projection confidence (" + std::to_string(proj_conf) +
            ") must be strictly below source confidence (" +
            std::to_string(source_conf) + "): a projection is a hypothesis");
    }

    if (proj_conf >= 0.8 && differences == 0) {
        violations.push_back(
            "high confidence projection with zero declared differences: "
            "cross-domain projection always entails differences");
    }

    if (!target.empty() && trim(artifact).empty()) {
        violations.push_back("projection to '" + target + "' has empty output");
    }

    if (!violations.empty()) {
        return VerificationResult::fail("projection overclaims", violations);
    }
    return VerificationResult::pass("projection is appropriately hedged");
}

// ---------------------------------------------------------------------------
// ContainsVerifier
// ---------------------------------------------------------------------------

VerificationResult ContainsVerifier::verify(const std::string& artifact,
                                            const std::string& spec) const {
    auto lower = [](std::string s) {
        for (char& c : s) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return s;
    };
    const std::string hay = lower(artifact);
    std::vector<std::string> missing;
    std::string cur;
    std::stringstream ss(spec);
    while (std::getline(ss, cur, ',')) {
        const size_t b = cur.find_first_not_of(" \t");
        const size_t e = cur.find_last_not_of(" \t");
        if (b == std::string::npos) continue;
        cur = cur.substr(b, e - b + 1);
        if (cur.empty()) continue;
        if (hay.find(lower(cur)) == std::string::npos) missing.push_back(cur);
    }
    if (!missing.empty()) {
        return VerificationResult::fail("missing required terms", missing);
    }
    return VerificationResult::pass("all required terms present");
}

// ---------------------------------------------------------------------------
// SemanticVerifier
// ---------------------------------------------------------------------------

namespace {

std::string to_lower_copy(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string trim_copy(const std::string& s) {
    const size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    const size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

bool is_word_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

// Busca `term` en `hay` exigiendo frontera de palabra en ambos extremos.
// El término se compara en minúsculas; `hay` debe venir ya en minúsculas.
bool contains_word(const std::string& hay, const std::string& term) {
    if (term.empty()) return false;
    size_t pos = 0;
    while ((pos = hay.find(term, pos)) != std::string::npos) {
        const bool left_ok = (pos == 0) || !is_word_char(hay[pos - 1]);
        const size_t end = pos + term.size();
        const bool right_ok = (end >= hay.size()) || !is_word_char(hay[end]);
        if (left_ok && right_ok) return true;
        pos = end;
    }
    return false;
}

}  // namespace

VerificationResult SemanticVerifier::verify(const std::string& artifact,
                                            const std::string& spec) const {
    const std::string trimmed = trim_copy(artifact);
    if (trimmed.empty()) {
        return VerificationResult::fail("empty artifact");
    }

    // Un marcador de error del motor ("<solver: ...>", "<compose: ...>",
    // "<generation failed: ...>") significa que NO hubo respuesta. Aunque el
    // texto contenga los términos esperados por casualidad, no es un acierto.
    if (trimmed.front() == '<' && trimmed.back() == '>') {
        return VerificationResult::fail("artifact is an error marker, not a response: " +
                                        trimmed);
    }

    const std::string hay = to_lower_copy(trimmed);
    std::vector<std::string> missing;
    std::vector<std::string> present_forbidden;

    std::stringstream ss(spec);
    std::string raw;
    while (std::getline(ss, raw, '|')) {
        std::string term = trim_copy(raw);
        if (term.empty()) continue;

        bool forbidden = false;
        if (term.front() == '!') {
            forbidden = true;
            term = trim_copy(term.substr(1));
        } else if (term.front() == '+') {
            term = trim_copy(term.substr(1));
        }
        if (term.empty()) continue;

        const std::string needle = to_lower_copy(term);
        const bool found = contains_word(hay, needle);

        if (forbidden) {
            if (found) present_forbidden.push_back(term);
        } else {
            if (!found) missing.push_back(term);
        }
    }

    if (!missing.empty() || !present_forbidden.empty()) {
        std::vector<std::string> violations;
        for (const auto& m : missing) {
            violations.push_back("falta el termino requerido: '" + m + "'");
        }
        for (const auto& f : present_forbidden) {
            violations.push_back("aparece un termino prohibido: '" + f + "'");
        }
        return VerificationResult::fail("semantic check failed", violations);
    }

    return VerificationResult::pass("semantic check passed");
}

// ---------------------------------------------------------------------------
// AetherLangVerifier
// ---------------------------------------------------------------------------

VerificationResult AetherLangVerifier::verify(const std::string& artifact,
                                              const std::string& spec) const {
    if (artifact.empty()) {
        return VerificationResult::fail("empty program");
    }
    AetherLangInterpreter interp;
    const auto run = interp.run(artifact);
    if (!run.ok) {
        return VerificationResult::fail("interpreter rejected the program: " + run.error);
    }

    auto trim = [](std::string s) {
        const size_t b = s.find_first_not_of(" \t\r\n");
        if (b == std::string::npos) return std::string{};
        const size_t e = s.find_last_not_of(" \t\r\n");
        return s.substr(b, e - b + 1);
    };

    const std::string want = trim(spec);
    std::string got;
    for (const auto& line : run.output) {
        if (!got.empty()) got += "\n";
        got += trim(line);
    }

    if (got != want) {
        return VerificationResult::fail("output mismatch: expected '" + want + "' got '" + got + "'");
    }
    return VerificationResult::pass("program ran and produced the expected output");
}

// ---------------------------------------------------------------------------
// PertinenceVerifier
// ---------------------------------------------------------------------------

namespace {

// Divide el texto en oraciones por '.', ';' y saltos de linea. Cada oracion se
// normaliza a minusculas y se le quitan articulos determinados/indeterminados
// para que "un perro es un animal" y "perro es animal" sean equivalentes.
std::vector<std::string> split_sentences(const std::string& text) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : text) {
        if (c == '.' || c == ';' || c == '\n') {
            const std::string t = trim_copy(cur);
            if (!t.empty()) out.push_back(to_lower_copy(t));
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    const std::string t = trim_copy(cur);
    if (!t.empty()) out.push_back(to_lower_copy(t));
    return out;
}

// Extrae el sujeto de la pregunta. Devuelve "" si no lo reconoce.
std::string extract_subject(const std::string& question) {
    const std::string q = to_lower_copy(question);
    static const std::vector<std::string> markers = {
        "que es un ", "que es una ", "que es el ", "que es la ",
        "que es ", "que son los ", "que son las ", "que son ",
        "es un ", "es una ", "es el ", "es la ",
    };
    for (const auto& m : markers) {
        const size_t pos = q.find(m);
        if (pos == std::string::npos) continue;
        size_t start = pos + m.size();
        // El sujeto termina en el primer espacio que precede a un verbo, o al
        // final. Tomamos hasta el primer '?' o hasta el final.
        size_t end = q.find('?', start);
        if (end == std::string::npos) end = q.size();
        std::string subj = trim_copy(q.substr(start, end - start));
        // Cortamos en el primer " es " o " son " si aparece.
        const size_t cut = subj.find(" es ");
        if (cut != std::string::npos) subj = trim_copy(subj.substr(0, cut));
        if (!subj.empty()) return subj;
    }
    return {};
}

// Verifica que `subject` y `predicate` esten ligados en alguna oracion.
// Acepta las formas:
//   "<subject> es <predicate>"        (definicion directa)
//   "<subject> <predicate>"            (yuxtaposicion)
//   "<predicate> es <subject>"         (definicion invertida)
//   "<predicate> ... <subject>"        (sujeto en cola)
// Rechaza si aparecen en oraciones distintas (eco de hechos sueltos).
bool linked_in_any_sentence(const std::vector<std::string>& sentences,
                            const std::string& subject,
                            const std::string& predicate) {
    if (subject.empty()) {
        // Sin sujeto reconocible: basta con que el predicado aparezca.
        for (const auto& s : sentences) {
            if (contains_word(s, predicate)) return true;
        }
        return false;
    }
    for (const auto& s : sentences) {
        const bool has_subj = contains_word(s, subject);
        const bool has_pred = contains_word(s, predicate);
        if (has_subj && has_pred) return true;
    }
    return false;
}

}  // namespace

VerificationResult PertinenceVerifier::verify(const std::string& artifact,
                                              const std::string& spec) const {
    const std::string trimmed = trim_copy(artifact);
    if (trimmed.empty()) {
        return VerificationResult::fail("empty artifact");
    }
    if (trimmed.front() == '<' && trimmed.back() == '>') {
        return VerificationResult::fail("artifact is an error marker, not a response: " +
                                        trimmed);
    }

    // Spec: "<pregunta>||<sujeto1=> predicado1|sujeto2=> predicado2|...>"
    const size_t sep = spec.find("||");
    if (sep == std::string::npos) {
        return VerificationResult::fail("malformed spec: missing '||' separator");
    }
    const std::string question = trim_copy(spec.substr(0, sep));
    const std::string reqs = trim_copy(spec.substr(sep + 2));

    const auto question_subject = extract_subject(question);
    const auto sentences = split_sentences(trimmed);

    std::vector<std::string> violations;

    // El artefacto no puede ser un simple eco de la pregunta.
    if (!question.empty()) {
        const std::string q_norm = to_lower_copy(trim_copy(question));
        for (const auto& s : sentences) {
            if (s == q_norm) {
                violations.push_back("la respuesta repite la pregunta sin contestarla");
                break;
            }
        }
    }

    // Cada requisito "sujeto=> predicado" debe estar ligado en alguna oracion.
    std::stringstream ss(reqs);
    std::string raw;
    bool any_requirement = false;
    while (std::getline(ss, raw, '|')) {
        std::string item = trim_copy(raw);
        if (item.empty()) continue;

        // El '!' puede ir al inicio del requisito completo ("!sujeto=> pred")
        // o al inicio del predicado ("sujeto=> !pred"). Ambos significan lo
        // mismo: prohibir que sujeto y predicado aparezcan ligados.
        bool forbidden = false;
        if (item.front() == '!') {
            forbidden = true;
            item = trim_copy(item.substr(1));
        }

        std::string subject;
        std::string predicate = item;
        const size_t arrow = item.find("=>");
        if (arrow != std::string::npos) {
            subject = trim_copy(item.substr(0, arrow));
            predicate = trim_copy(item.substr(arrow + 2));
        }
        if (!predicate.empty() && predicate.front() == '!') {
            forbidden = true;
            predicate = trim_copy(predicate.substr(1));
        }
        // Si el sujeto del requisito esta vacio, usamos el de la pregunta.
        if (subject.empty()) subject = question_subject;

        if (predicate.empty()) continue;
        any_requirement = true;

        const std::string pred_l = to_lower_copy(predicate);
        const std::string subj_l = to_lower_copy(subject);
        const bool linked = linked_in_any_sentence(sentences, subj_l, pred_l);

        if (forbidden) {
            if (linked) {
                violations.push_back("aparece una afirmacion prohibida: '" + subject +
                                     " -> " + predicate + "'");
            }
        } else {
            if (!linked) {
                if (subject.empty()) {
                    violations.push_back("falta el predicado requerido: '" + predicate + "'");
                } else {
                    violations.push_back("la respuesta no liga '" + subject + "' con '" +
                                         predicate + "' en la misma oracion");
                }
            }
        }
    }

    if (!any_requirement) {
        return VerificationResult::fail("malformed spec: no requirements");
    }

    if (!violations.empty()) {
        return VerificationResult::fail("pertinence check failed", violations);
    }
    return VerificationResult::pass("response answers the question");
}

}  // namespace nexus::evaluation
