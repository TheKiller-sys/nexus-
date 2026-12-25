#pragma once

// ConceptualRetrievalEngine — convierte una intención en conocimiento utilizable.
//
// El problema que resuelve: tener conocimiento en el grafo no significa que el
// generador lo use. Hoy ProblemSolver clasifica la intención por patrones
// léxicos y elige un shape del catálogo sin consultar AtomStore.
//
// Este motor hace la consulta: dada una intención y su SemanticFrame, recupera
// los conceptos focales, las relaciones que los conectan, las reglas cuyo
// antecedente encaja, las invariantes del GeneralizationEngine, y — lo más
// importante — declara qué falta para poder resolver el problema.
//
// Distingue explícitamente:
//   - hechos conocidos (conceptos y relaciones del store)
//   - inferencias (invariantes extraídas por GeneralizationEngine)
//   - ausencias (roles del frame sin concepto en el store)
//
// No inventa. Si un rol no tiene concepto, va a `missing`.

#include "cognitive_atoms/atom_store.hpp"
#include "reasoning_engine/generalization.hpp"
#include "semantic_engine/semantic_engine.hpp"

#include <map>
#include <string>
#include <vector>

namespace nexus::reasoning {

/// Un hecho recuperado del grafo, con su procedencia.
struct RetrievedFact {
    enum class Origin {
        Known,       ///< concepto o relación directamente en el store
        Inferred,    ///< invariante extraída por GeneralizationEngine
        Rule,        ///< regla cuyo antecedente encaja
    };

    Origin origin{Origin::Known};
    ConceptId subject;
    ConceptId object;
    RelationKind relation{RelationKind::IsA};
    std::string label;
    std::string description;
    double confidence{0.5};

    /// Verdadero si la relación conecta conceptos CONSOLIDADOS del store.
    ///
    /// El SemanticEngine crea un concepto efímero por cada palabra de contenido
    /// al interpretar una frase, y los relaciona entre sí. Esas aristas existen
    /// en el store pero no son conocimiento: son el eco del propio turno. Una
    /// relación solo cuenta como estructura si ambos extremos tienen soporte
    /// acumulado (mass >= 1) o procedencia externa (Import/Evolution/Observation).
    bool grounded{false};
};

/// Contexto estructurado que el solver consume. No es una bolsa de conceptos:
/// es información con procedencia y con huecos declarados.
struct ConceptualContext {
    /// Conceptos identificados directamente en la intención.
    std::vector<ConceptId> focal;

    /// Relaciones recuperadas (salientes y entrantes) de los focales.
    std::vector<RetrievedFact> relations;

    /// Reglas del store cuyo antecedente cubre parte de los focales.
    std::vector<RetrievedFact> applicable_rules;

    /// Invariantes extraídas por GeneralizationEngine sobre los focales.
    std::vector<Invariant> invariants;

    /// Rol semántico del frame -> concepto del store. Solo los que resolvieron.
    std::map<std::string, ConceptId> role_bindings;

    /// Roles del frame que NO tienen concepto. Esto es lo que el solver debe
    /// tratar como desconocido en vez de inventar.
    std::vector<std::string> missing;

    /// Tokens significativos de la intención que NO existen en el store.
    ///
    /// Esto es la prueba dura de desconocimiento. El SemanticEngine crea un
    /// concepto efímero por cada palabra al interpretar la frase, así que
    /// `focal` puede estar lleno de conceptos que nacieron en este mismo turno.
    /// Un token que no estaba en el store ANTES de interpretar es una palabra
    /// que el sistema no conoce, y ninguna estructura la respalda.
    std::vector<std::string> unknown_tokens;

    /// Tokens significativos de la intención que SÍ existen en el store.
    std::vector<std::string> known_tokens;

    /// Verdadero si hay al menos un focal y ninguna ausencia crítica.
    [[nodiscard]] bool usable() const noexcept { return !focal.empty() && missing.empty(); }

    /// Relaciones con `grounded == true`. Son las únicas que cuentan como
    /// estructura: las demás son ecos del parser en este turno.
    [[nodiscard]] std::size_t grounded_relations() const noexcept {
        std::size_t n = 0;
        for (const auto& r : relations) {
            if (r.grounded) ++n;
        }
        return n;
    }

    /// Verdadero si el contexto aporta estructura real (relaciones consolidadas,
    /// reglas o invariantes). Palabras sueltas no son conocimiento.
    [[nodiscard]] bool has_structure() const noexcept {
        return grounded_relations() > 0 || !applicable_rules.empty() || !invariants.empty();
    }

    /// Verdadero si la intención está mayoritariamente compuesta por palabras
    /// que el sistema no conocía antes de este turno.
    ///
    /// Es la prueba de desconocimiento que no se puede falsear con conceptos
    /// efímeros: si de 3 tokens significativos ninguno estaba en el store, el
    /// sistema no tiene base para resolver la intención, por mucha estructura
    /// que el parser haya creado al leerla.
    [[nodiscard]] bool mostly_unknown() const noexcept {
        const std::size_t total = known_tokens.size() + unknown_tokens.size();
        if (total == 0) return true;
        return known_tokens.empty();
    }

    /// Verdadero si se recuperó algo en absoluto.
    [[nodiscard]] bool empty() const noexcept {
        return focal.empty() && relations.empty() && invariants.empty();
    }
};

/// Motor de recuperación conceptual. Sin estado: opera sobre el store recibido.
class ConceptualRetrievalEngine {
public:
    /// Profundidad de expansión por vecindad. 2 cubre "X es-a Y, Y tiene Z".
    explicit ConceptualRetrievalEngine(std::size_t depth = 2,
                                       std::size_t maxNeighbours = 32)
        : depth_(depth), maxNeighbours_(maxNeighbours) {}

    /// Recupera contexto para una intención. `frame` puede venir vacío (todos
    /// los roles en nullopt); en ese caso solo se usan los tokens del texto.
    [[nodiscard]] ConceptualContext retrieve(const std::string& intent,
                                             const SemanticFrame& frame,
                                             const AtomStore& store,
                                             GeneralizationEngine& gen) const;

private:
    std::size_t depth_;
    std::size_t maxNeighbours_;
};

/// Extrae las palabras significativas de una intención (minúsculas, sin
/// stopwords, longitud >= 3). Expuesto para tests y para el solver.
[[nodiscard]] std::vector<std::string> significant_tokens(const std::string& intent);

}  // namespace nexus::reasoning
