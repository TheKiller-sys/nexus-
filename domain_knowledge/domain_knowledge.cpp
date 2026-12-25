#include "domain_knowledge/domain_knowledge.hpp"

#include <algorithm>
#include <sstream>
#include <utility>

namespace nexus::domain {

DomainKnowledge::DomainKnowledge()
    : ontology_(DomainOntology::with_seeds()), mapper_(IntentMapper::with_seeds()) {}

CorpusReport DomainKnowledge::ingest(const std::string& project, const std::string& root,
                                     std::size_t maxFiles) {
    CorpusLoader loader;
    CorpusReport report = loader.load_project(project, root, patterns_, errors_, maxFiles);
    reports_.push_back(report);
    return report;
}

GenerationResult DomainKnowledge::generate(
    const std::string& intent, Competence competence, const std::string& language,
    const std::vector<std::pair<std::string, std::string>>& values) const {
    CodeSynthesizer synth(mapper_);
    GenerationResult result = synth.generate(intent, competence, language, values, patterns_);

    // F7: si el corpus no tiene nada para este lenguaje, intentar derivar desde
    // una gramática enseñada. Esto es lo que permite generar código en un
    // lenguaje que nunca apareció en ningún corpus.
    if (!result.ok) {
        for (const auto& g : grammars_) {
            if (!language.empty() && g.name != language) continue;
            DerivedProgram d = GrammarDeriver::derive(g, intent, values);
            if (!d.ok) continue;

            GeneratedCode code;
            code.code = d.code;
            code.pattern_id = "grammar:" + g.name + ":" + d.productions_used.front();
            code.language = g.name;
            code.confidence = d.confidence;
            code.verified = false;
            code.verification_note = "derivado desde gramática '" + g.name + "', no verificado";
            for (const auto& p : d.productions_used) code.applied_concepts.push_back(p);
            for (const auto& s : d.unfilled_slots) code.warnings.push_back("slot sin valor: " + s);

            result.ok = true;
            result.reason = d.reason;
            result.best = std::move(code);
            return result;
        }
        if (!grammars_.empty()) {
            result.reason += " (tampoco derivable desde gramática)";
        }
    }
    return result;
}

void DomainKnowledge::learn_grammar(const std::string& name, const std::string& rules_text) {
    Grammar g = GrammarParser::parse(name, rules_text);
    if (!g.valid()) return;
    for (auto& existing : grammars_) {
        if (existing.name == name) {
            existing = std::move(g);
            return;
        }
    }
    grammars_.push_back(std::move(g));
}

DerivedProgram DomainKnowledge::derive_from_grammar(
    const std::string& grammar_name, const std::string& intent,
    const std::vector<std::pair<std::string, std::string>>& values) const {
    for (const auto& g : grammars_) {
        if (g.name != grammar_name) continue;
        return GrammarDeriver::derive(g, intent, values);
    }
    DerivedProgram out;
    out.reason = "gramática no enseñada: " + grammar_name;
    return out;
}

void DomainKnowledge::feedback(const std::string& intent, const std::string& pattern_id,
                               bool accepted) {
    if (accepted) {
        mapper_.register_success(intent, pattern_id);
    } else {
        mapper_.register_failure(intent, pattern_id);
    }
}

std::vector<ErrorPattern> DomainKnowledge::diagnose(const std::string& log) const {
    ErrorPatternExtractor extractor;
    std::vector<ErrorPattern> found = extractor.from_build_log(log);
    auto from_types = extractor.from_typecheck_log(log);
    found.insert(found.end(), from_types.begin(), from_types.end());

    // Enriquecer con lo ya aprendido del corpus: si el id coincide, sumar
    // ocurrencias y ejemplos para que el diagnóstico gane contexto.
    for (auto& f : found) {
        for (const auto& known : errors_) {
            if (known.id == f.id) {
                f.occurrences += known.occurrences;
                for (const auto& ex : known.examples) {
                    if (f.examples.size() < 32) f.examples.push_back(ex);
                }
                break;
            }
        }
    }
    return found;
}

std::string DomainKnowledge::summary() const {
    std::ostringstream os;
    os << "patrones de código: " << patterns_.size() << "\n";
    os << "patrones de error:   " << errors_.size() << "\n";
    os << "conceptos ontología: " << ontology_.size() << "\n";
    os << "mapeos intención:    " << mapper_.mappings().size() << "\n";

    std::size_t total_freq = 0;
    for (const auto& p : patterns_) total_freq += p.frequency;
    os << "ocurrencias totales: " << total_freq << "\n";

    if (!reports_.empty()) {
        os << "\nproyectos ingeridos:\n";
        for (const auto& r : reports_) {
            os << "  " << r.project << ": " << r.files_scanned << " archivos, "
               << r.patterns_found << " patrones, " << r.errors_found << " errores\n";
            for (const auto& s : r.skipped_reasons) {
                os << "    aviso: " << s << "\n";
            }
        }
    }
    return os.str();
}

// Serializa el corpus. Formato:
//   NEXUS_DOMAIN_V1
//   P <id>|<language>|<construct>|<freq>|<quality>|<verified>|<skeleton>|<slots csv>|<competences csv>|<examples csv>
//   E <id>|<symptom>|<root_cause>|<occurrences>|<remedies csv>
//   M <intent_key>|<competence>|<language>|<support>|<refutations>|<pattern_ids csv>
// Los campos de texto libre pueden contener '|'; por eso el skeleton va al final
// de su bloque y los ejemplos se separan por '\x1f' en vez de coma.
namespace {
constexpr char kFieldSep = '|';
constexpr char kListSep = '\x1f';

// El skeleton es código: contiene '|', saltos de línea y cualquier cosa.
// Se codifica con escapes para que no rompa el formato de línea.
std::string escape_field(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '|':  out += "\\p"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            default:   out.push_back(c); break;
        }
    }
    return out;
}

std::string unescape_field(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\' || i + 1 >= s.size()) {
            out.push_back(s[i]);
            continue;
        }
        switch (s[++i]) {
            case 'p': out.push_back('|'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case '\\': out.push_back('\\'); break;
            default:  out.push_back(s[i]); break;
        }
    }
    return out;
}

std::string join_list(const std::vector<std::string>& v) {
    std::string out;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i) out.push_back(kListSep);
        out += v[i];
    }
    return out;
}

std::vector<std::string> split_list(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == kListSep) {
            out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

Competence competence_from_name(const std::string& n) {
    if (n == "declare") return Competence::Declare;
    if (n == "control") return Competence::Control;
    if (n == "abstract") return Competence::Abstract;
    if (n == "organize") return Competence::Organize;
    if (n == "persist") return Competence::Persist;
    if (n == "communicate") return Competence::Communicate;
    if (n == "concurrent") return Competence::Concurrent;
    if (n == "verify") return Competence::Verify;
    if (n == "secure") return Competence::Secure;
    return Competence::Optimize;
}
}  // namespace

std::string DomainKnowledge::serialize() const {
    std::ostringstream os;
    os << "NEXUS_DOMAIN_V1\n";

    for (const auto& p : patterns_) {
        std::ostringstream comps;
        for (std::size_t i = 0; i < p.competences.size(); ++i) {
            if (i) comps << ',';
            comps << competence_name(p.competences[i]);
        }
        os << "P " << p.id << kFieldSep << p.language << kFieldSep << p.construct << kFieldSep
           << p.frequency << kFieldSep << p.quality << kFieldSep << (p.verified ? 1 : 0)
           << kFieldSep << comps.str() << kFieldSep << join_list(p.slots) << kFieldSep
           << join_list(p.examples) << kFieldSep << escape_field(p.skeleton) << "\n";
    }

    for (const auto& e : errors_) {
        os << "E " << e.id << kFieldSep << e.symptom << kFieldSep << e.root_cause << kFieldSep
           << e.occurrences << kFieldSep << join_list(e.remedies) << "\n";
    }

    for (const auto& m : mapper_.mappings()) {
        os << "M " << m.intent_key << kFieldSep << competence_name(m.competence) << kFieldSep
           << m.language << kFieldSep << m.support << kFieldSep << m.refutations << kFieldSep
           << join_list(m.pattern_ids) << "\n";
    }

    // Gramáticas enseñadas: sin esto, todo lo aprendido con learn_grammar se
    // perdía al reiniciar y el deriver quedaba vacío tras cada arranque.
    for (const auto& g : grammars_) {
        os << "G " << escape_field(g.name) << kFieldSep << join_list(g.terminals) << kFieldSep
           << join_list(g.operators) << "\n";
        for (const auto& p : g.productions) {
            os << "R " << escape_field(p.id) << kFieldSep << escape_field(p.lhs) << kFieldSep
               << escape_field(p.rhs) << kFieldSep << escape_field(p.semantic) << kFieldSep
               << join_list(p.triggers) << kFieldSep << p.support << kFieldSep << p.confidence
               << "\n";
        }
    }
    return os.str();
}

bool DomainKnowledge::deserialize(const std::string& data) {
    std::istringstream in(data);
    std::string line;
    if (!std::getline(in, line)) return false;
    if (line != "NEXUS_DOMAIN_V1") return false;

    patterns_.clear();
    errors_.clear();
    grammars_.clear();
    IntentMapper fresh;

    while (std::getline(in, line)) {
        if (line.size() < 3) continue;
        const char tag = line[0];
        std::istringstream ls(line.substr(2));
        std::string field;
        std::vector<std::string> f;
        while (std::getline(ls, field, kFieldSep)) f.push_back(field);

        if (tag == 'G' && f.size() >= 3) {
            Grammar g;
            g.name = unescape_field(f[0]);
            g.terminals = split_list(f[1]);
            g.operators = split_list(f[2]);
            grammars_.push_back(std::move(g));
        } else if (tag == 'R' && f.size() >= 7) {
            if (grammars_.empty()) continue;
            GrammarProduction p;
            p.id = unescape_field(f[0]);
            p.lhs = unescape_field(f[1]);
            p.rhs = unescape_field(f[2]);
            p.semantic = unescape_field(f[3]);
            p.triggers = split_list(f[4]);
            try {
                p.support = static_cast<std::size_t>(std::stoull(f[5]));
                p.confidence = std::stod(f[6]);
            } catch (const std::exception&) {
                continue;
            }
            // Los slots se derivan del rhs, igual que hace GrammarParser.
            std::size_t pos = 0;
            while ((pos = p.rhs.find('<', pos)) != std::string::npos) {
                std::size_t end = p.rhs.find('>', pos);
                if (end == std::string::npos) break;
                p.slots.push_back(p.rhs.substr(pos + 1, end - pos - 1));
                pos = end + 1;
            }
            grammars_.back().productions.push_back(std::move(p));
        } else if (tag == 'P' && f.size() >= 10) {
            CodePattern p;
            p.id = f[0];
            p.language = f[1];
            p.construct = f[2];
            try {
                p.frequency = static_cast<std::size_t>(std::stoull(f[3]));
                p.quality = std::stod(f[4]);
            } catch (const std::exception&) {
                continue;
            }
            p.verified = f[5] == "1";
            std::istringstream cs(f[6]);
            std::string c;
            while (std::getline(cs, c, ',')) {
                if (!c.empty()) p.competences.push_back(competence_from_name(c));
            }
            p.slots = split_list(f[7]);
            p.examples = split_list(f[8]);
            // El skeleton va al final y está escapado: nunca contiene '|'.
            p.skeleton = unescape_field(f[9]);
            patterns_.push_back(std::move(p));
        } else if (tag == 'E' && f.size() >= 5) {
            ErrorPattern e;
            e.id = f[0];
            e.symptom = f[1];
            e.root_cause = f[2];
            try {
                e.occurrences = static_cast<std::size_t>(std::stoull(f[3]));
            } catch (const std::exception&) {
                continue;
            }
            e.remedies = split_list(f[4]);
            errors_.push_back(std::move(e));
        } else if (tag == 'M' && f.size() >= 6) {
            IntentMapping m;
            m.intent_key = f[0];
            m.competence = competence_from_name(f[1]);
            m.language = f[2];
            try {
                m.support = static_cast<std::size_t>(std::stoull(f[3]));
                m.refutations = static_cast<std::size_t>(std::stoull(f[4]));
            } catch (const std::exception&) {
                continue;
            }
            m.pattern_ids = split_list(f[5]);
            m.recompute_confidence();
            fresh.add_mapping(m);
        }
    }

    // Los mapeos cargados se suman a las semillas: si el corpus trae uno con la
    // misma clave, add_mapping fusiona soporte y refutaciones.
    const IntentMapper seeds = IntentMapper::with_seeds();
    for (const auto& seed : seeds.mappings()) fresh.add_mapping(seed);
    mapper_ = std::move(fresh);
    return true;
}

std::string format_pattern(const CodePattern& p) {
    std::ostringstream os;
    os << p.id << " [" << p.language << "/" << p.construct << "]"
       << " x" << p.frequency << " q=" << p.quality;
    if (!p.examples.empty()) {
        os << "  ← " << p.examples.front();
    }
    return os.str();
}

std::string format_error(const ErrorPattern& e) {
    std::ostringstream os;
    os << e.id << " x" << e.occurrences << "\n";
    os << "  síntoma:    " << e.symptom << "\n";
    os << "  causa raíz: " << e.root_cause << "\n";
    if (!e.remedies.empty()) {
        os << "  remedio:    " << e.remedies.front() << "\n";
    }
    return os.str();
}

}  // namespace nexus::domain
