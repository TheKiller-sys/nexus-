#include "domain_knowledge/schema_projector.hpp"

#include <algorithm>
#include <sstream>

namespace nexus::domain {

namespace {

// Slots que no cambian entre dominios: describen la naturaleza del concepto.
bool is_invariant(const std::string& slot_name) {
    return slot_name == "es_un" || slot_name == "criterio";
}

std::string lower(const std::string& s) {
    std::string out = s;
    for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// Hechos por defecto de dominios que NEXUS conoce de fábrica. No es conocimiento
// aprendido: es el mínimo para que la proyección no sea ciega. Se marcan como
// diferencias explícitas, no se inventan.
struct DomainFact {
    const char* domain;
    const char* attribute;
    const char* value;
};

const DomainFact kKnownFacts[] = {
    {"typescript", "tipado", "estatico y fuerte"},
    {"typescript", "sintaxis", "llaves y punto y coma opcional"},
    {"typescript", "riesgo", "usar any anula el sistema de tipos"},
    {"rust", "tipado", "estatico y fuerte"},
    {"rust", "sintaxis", "llaves, sin recolector de basura"},
    {"rust", "riesgo", "pelearse con el borrow checker en vez de disenar con el"},
    {"cpp", "tipado", "estatico y debil"},
    {"cpp", "sintaxis", "llaves, compilacion separada"},
    {"cpp", "riesgo", "gestion manual de memoria si no se usa RAII"},
    {"python", "tipado", "dinamico y fuerte"},
    {"python", "sintaxis", "indentacion significativa"},
    {"python", "riesgo", "errores de tipo en tiempo de ejecucion"},
    {"javascript", "tipado", "dinamico y debil"},
    {"javascript", "sintaxis", "llaves, coerciones implicitas"},
    {"javascript", "riesgo", "comparaciones con == y coerciones silenciosas"},
};

}  // namespace

Projection SchemaProjector::project(
    const ConceptSchema& schema, const std::string& target_domain,
    const std::vector<std::pair<std::string, std::string>>& known_target_facts) const {
    Projection p;
    p.source_schema = schema.id;
    p.target_domain = target_domain;
    p.id = schema.id + "->" + target_domain;

    // 1. Copiar slots invariantes.
    for (const auto& sl : schema.slots) {
        if (is_invariant(sl.name)) {
            p.projected_slots.push_back(sl);
        }
    }

    // 2. Reunir hechos del dominio destino: los pasados + los de fábrica.
    std::vector<std::pair<std::string, std::string>> facts = known_target_facts;
    const std::string target_low = lower(target_domain);
    for (const auto& f : kKnownFacts) {
        if (target_low == f.domain) {
            facts.emplace_back(f.attribute, f.value);
        }
    }

    // 3. Proyectar slots variables usando los hechos.
    for (const auto& sl : schema.slots) {
        if (is_invariant(sl.name)) continue;
        if (sl.name == "uso_correcto") {
            SchemaSlot projected = sl;
            projected.examples.clear();
            p.projected_slots.push_back(projected);

            // Diferencias derivadas de los hechos conocidos.
            for (const auto& kv : facts) {
                if (kv.first == "tipado") {
                    p.differences.push_back(
                        target_domain + " es " + kv.second +
                        ": 'tipado adecuado' se interpreta segun ese regimen");
                } else if (kv.first == "riesgo") {
                    p.differences.push_back("en " + target_domain + ": " + kv.second);
                } else if (kv.first == "sintaxis") {
                    p.differences.push_back(
                        "sintaxis distinta (" + kv.second +
                        "); el criterio de legibilidad se mantiene");
                }
            }
        } else if (sl.name == "propiedades") {
            SchemaSlot projected = sl;
            projected.examples.clear();
            p.projected_slots.push_back(projected);
        }
    }

    // 4. Lo que no sabemos del dominio destino.
    bool has_tipado = false, has_sintaxis = false;
    for (const auto& kv : facts) {
        if (kv.first == "tipado") has_tipado = true;
        if (kv.first == "sintaxis") has_sintaxis = true;
    }
    if (!has_tipado) p.unknown.push_back("regimen de tipado de " + target_domain);
    if (!has_sintaxis) p.unknown.push_back("sintaxis de " + target_domain);

    // 5. Confianza: nunca 1.0. Baja si hay huecos.
    double coverage = 1.0;
    if (!has_tipado) coverage -= 0.25;
    if (!has_sintaxis) coverage -= 0.15;
    if (facts.empty()) coverage -= 0.2;
    p.confidence = schema.confidence * coverage * 0.8;
    if (p.confidence < 0.05) p.confidence = 0.05;
    if (p.confidence > 0.95) p.confidence = 0.95;
    p.verified = false;

    // 6. Racional: cadena de derivación legible.
    std::ostringstream r;
    r << "derivado de '" << schema.id << "' (confianza " << schema.confidence << ")";
    if (!schema.instances.empty()) {
        r << " observado en";
        for (const auto& i : schema.instances) r << ' ' << i;
    }
    if (!p.differences.empty()) {
        r << "; " << p.differences.size() << " diferencia(s) aplicada(s)";
    }
    if (!p.unknown.empty()) {
        r << "; " << p.unknown.size() << " hueco(s) de conocimiento";
    }
    p.rationale = r.str();
    return p;
}

void SchemaProjector::confirm(Projection& p) {
    ++p.confirmations;
    p.verified = true;
    p.confidence = std::min(0.99, p.confidence + 0.1);
}

void SchemaProjector::refute(Projection& p, ConceptSchema& schema,
                             const std::string& reason) {
    ++p.refutations;
    p.verified = false;
    p.confidence = std::max(0.05, p.confidence * 0.7);
    schema.add_exception("en " + p.target_domain + ": " + reason);
    schema.recompute_confidence();
}

std::string SchemaProjector::format(const Projection& p) {
    std::ostringstream os;
    os << "proyeccion " << p.id << "\n";
    os << "  confianza: " << p.confidence
       << (p.verified ? " (verificada)" : " (hipotesis)") << "\n";
    os << "  slots proyectados:\n";
    for (const auto& sl : p.projected_slots) {
        os << "    " << sl.name << ": " << sl.value << "\n";
    }
    if (!p.differences.empty()) {
        os << "  diferencias:\n";
        for (const auto& d : p.differences) os << "    - " << d << "\n";
    }
    if (!p.unknown.empty()) {
        os << "  desconocido:\n";
        for (const auto& u : p.unknown) os << "    - " << u << "\n";
    }
    os << "  racional: " << p.rationale << "\n";
    return os.str();
}

}  // namespace nexus::domain
