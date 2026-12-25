#include "reasoning_engine/conceptual_retrieval.hpp"

#include <algorithm>
#include <cctype>
#include <unordered_set>

namespace nexus::reasoning {
namespace {

const std::unordered_set<std::string>& stopwords() {
    static const std::unordered_set<std::string> kWords = {
        "que", "los", "las", "una", "uno", "unos", "unas", "del", "para",
        "por", "con", "sin", "como", "mas", "menos", "pero", "este", "esta",
        "esto", "estos", "estas", "ese", "esa", "eso", "esos", "esas", "aquel",
        "aquella", "que", "quien", "quienes", "cual", "cuales", "donde",
        "cuando", "cuanto", "cuanta", "cuantos", "cuantas", "porque",
        "entonces", "tambien", "solo", "todo", "toda", "todos", "todas",
        "hazme", "haz", "crea", "crear", "dame", "dar", "genera", "generar",
        "escribe", "escribir", "quiero", "necesito", "puedes", "podrias",
        "hacer", "hazlo", "hacerlo", "sobre", "entre", "desde", "hasta",
        "cada", "otro", "otra", "otros", "otras", "mismo", "misma",
        "codigo", "script", "programa", "funcion", "lenguaje", "ejemplo",
        "the", "and", "for", "with", "from", "that", "this", "into",
    };
    return kWords;
}

std::string lower(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

[[maybe_unused]] std::string lower_unused_marker() { return lower(""); }

bool is_word_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-';
}

}  // namespace

std::vector<std::string> significant_tokens(const std::string& intent) {
    std::vector<std::string> tokens;
    std::unordered_set<std::string> seen;
    std::string current;
    for (char c : intent) {
        if (is_word_char(c)) {
            current.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        } else {
            if (current.size() >= 3 && !stopwords().count(current) && !seen.count(current)) {
                seen.insert(current);
                tokens.push_back(current);
            }
            current.clear();
        }
    }
    if (current.size() >= 3 && !stopwords().count(current) && !seen.count(current)) {
        tokens.push_back(current);
    }
    return tokens;
}

ConceptualContext ConceptualRetrievalEngine::retrieve(const std::string& intent,
                                                     const SemanticFrame& frame,
                                                     const AtomStore& store,
                                                     GeneralizationEngine& gen) const {
    ConceptualContext ctx;

    // --- 1. Focales: roles del frame primero, tokens después ---------------
    auto push_focal = [&ctx](ConceptId id) {
        if (std::find(ctx.focal.begin(), ctx.focal.end(), id) == ctx.focal.end()) {
            ctx.focal.push_back(id);
        }
    };

    if (frame.agent.has_value()) {
        push_focal(*frame.agent);
        ctx.role_bindings["agent"] = *frame.agent;
    } else {
        ctx.missing.push_back("agent");
    }
    if (frame.predicate.has_value()) {
        push_focal(*frame.predicate);
        ctx.role_bindings["predicate"] = *frame.predicate;
    } else {
        ctx.missing.push_back("predicate");
    }
    if (frame.patient.has_value()) {
        push_focal(*frame.patient);
        ctx.role_bindings["patient"] = *frame.patient;
    } else {
        ctx.missing.push_back("patient");
    }
    for (ConceptId e : frame.entities) {
        push_focal(e);
    }

    // Tokens del texto: cubren el caso en que el frame no trae roles (intención
    // de síntesis, donde el parser no ve una oración declarativa).
    //
    // Aquí se separa lo que el sistema YA conocía de lo que no. Es la prueba
    // dura de desconocimiento: el SemanticEngine crea un concepto efímero por
    // cada palabra al interpretar la frase, así que `find_by_name` encuentra
    // siempre algo — el eco del propio turno. Buscar no basta.
    //
    // El criterio es el mismo que usa `grounded`: un concepto cuenta como
    // conocido si tiene soporte acumulado (mass >= 1) o procedencia externa
    // (Import/Evolution/Observation). Los efímeros del parser (UserInput,
    // mass < 1) NO son conocimiento previo.
    auto consolidated = [](const Concept* c) {
        if (c == nullptr) return false;
        if (c->confidence().mass >= 1.0) return true;
        const auto src = c->provenance().source;
        return src == Provenance::Source::Import || src == Provenance::Source::Evolution ||
               src == Provenance::Source::Observation;
    };

    for (const auto& token : significant_tokens(intent)) {
        bool known = false;
        for (ConceptId id : store.find_by_name(token)) {
            push_focal(id);
            if (consolidated(store.find(id))) known = true;
        }
        if (known) {
            ctx.known_tokens.push_back(token);
        } else {
            ctx.unknown_tokens.push_back(token);
        }
    }

    // --- 2. Relaciones de los focales --------------------------------------
    std::unordered_set<std::uint64_t> seenEdges;
    const std::size_t focalLimit = std::min<std::size_t>(ctx.focal.size(), maxNeighbours_);
    for (std::size_t i = 0; i < focalLimit; ++i) {
        const ConceptId id = ctx.focal[i];
        auto collect = [&](const std::vector<RelationId>& edges, bool outgoing) {
            for (RelationId rid : edges) {
                if (!seenEdges.insert(rid.value()).second) continue;
                const Relation* rel = store.find(rid);
                if (rel == nullptr) continue;
                RetrievedFact fact;
                fact.origin = RetrievedFact::Origin::Known;
                fact.subject = rel->from();
                fact.object = rel->to();
                fact.relation = rel->kind();
                fact.label = rel->label();
                fact.confidence = rel->confidence().value;
                const Concept* from = store.find(rel->from());
                const Concept* to = store.find(rel->to());

                // Consolidación: un concepto cuenta como conocido si tiene
                // soporte acumulado (mass >= 1) o procedencia externa. Los
                // efímeros del parser (UserInput, mass < 1) no son estructura.
                auto consolidated = [](const Concept* c) {
                    if (c == nullptr) return false;
                    if (c->confidence().mass >= 1.0) return true;
                    const auto src = c->provenance().source;
                    return src == Provenance::Source::Import ||
                           src == Provenance::Source::Evolution ||
                           src == Provenance::Source::Observation;
                };
                fact.grounded = consolidated(from) && consolidated(to);

                const std::string fromName = from ? from->canonical() : "?";
                const std::string toName = to ? to->canonical() : "?";
                fact.description = fromName + " " + rel->label() + " " + toName;
                (void)outgoing;
                ctx.relations.push_back(std::move(fact));
            }
        };
        collect(store.out_edges(id), true);
        collect(store.in_edges(id), false);
    }

    // --- 3. Reglas cuyo antecedente cubre parte de los focales -------------
    if (!ctx.focal.empty()) {
        store.for_each_rule([&](const Rule& rule) {
            std::size_t hits = 0;
            for (ConceptId a : rule.antecedents()) {
                if (std::find(ctx.focal.begin(), ctx.focal.end(), a) != ctx.focal.end()) {
                    ++hits;
                }
            }
            if (hits == 0) return;
            const double coverage = static_cast<double>(hits) /
                                    static_cast<double>(rule.antecedents().size());
            if (coverage < 0.5) return;
            RetrievedFact fact;
            fact.origin = RetrievedFact::Origin::Rule;
            fact.subject = rule.antecedents().front();
            fact.object = rule.consequent();
            fact.label = "rule";
            fact.description = rule.to_string();
            fact.confidence = rule.confidence().value;
            ctx.applicable_rules.push_back(std::move(fact));
        });
    }

    // --- 4. Invariantes sobre los focales ----------------------------------
    // extract_invariants() escanea el store entero; se filtra por relevancia
    // a los focales para no arrastrar invariantes de dominios ajenos.
    if (ctx.focal.size() >= 2) {
        auto all = gen.extract_invariants(2, 32);
        for (auto& inv : all) {
            bool relevant = std::find(ctx.focal.begin(), ctx.focal.end(), inv.anchor) !=
                            ctx.focal.end();
            if (!relevant) {
                for (ConceptId v : inv.varying) {
                    if (std::find(ctx.focal.begin(), ctx.focal.end(), v) != ctx.focal.end()) {
                        relevant = true;
                        break;
                    }
                }
            }
            if (relevant) {
                ctx.invariants.push_back(std::move(inv));
            }
        }
    }

    // Orden estable: reglas e invariantes por confianza descendente.
    std::sort(ctx.applicable_rules.begin(), ctx.applicable_rules.end(),
              [](const RetrievedFact& a, const RetrievedFact& b) {
                  return a.confidence > b.confidence;
              });
    std::sort(ctx.invariants.begin(), ctx.invariants.end(),
              [](const Invariant& a, const Invariant& b) {
                  return a.confidence > b.confidence;
              });

    return ctx;
}

}  // namespace nexus::reasoning
