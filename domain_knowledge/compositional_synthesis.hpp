#pragma once

#include "domain_knowledge/language_grammar.hpp"
#include "domain_knowledge/semantic_programming.hpp"
#include "infrastructure/config.hpp"

#include <optional>
#include <string>
#include <vector>

namespace nexus::domain {

/// Un fragmento composicional: una unidad de IR reutilizable con contrato.
/// No es una plantilla de texto: es una pieza de estructura con precondiciones
/// y postcondiciones que el motor puede componer y verificar (§6.1).
struct IRFragment {
    std::string id;                 ///< "loop_sum", "guard_positive"
    std::string semantic;           ///< "loop", "conditional", "assignment"
    std::vector<IRSymbol> symbols;  ///< símbolos que introduce
    std::vector<IRFlow> flows;      ///< flujo de control que aporta
    std::vector<std::string> inputs;
    std::vector<std::string> outputs;
    std::vector<std::string> preconditions;
    std::vector<std::string> postconditions;
    std::string pattern;            ///< forma textual con <slots>
    std::vector<std::string> slots;
    double confidence{0.5};
};

/// Una línea generada con su procedencia (§6.4). Sin trazabilidad no se puede
/// reparar, así que la síntesis no produce texto sin origen.
struct TracedLine {
    std::string text;
    std::string fragment_id;   ///< fragmento que la produjo
    std::string rule_id;       ///< producción de gramática, si vino de ahí
    std::size_t line{0};
};

/// Resultado de sintetizar un programa.
struct SynthesisResult {
    bool ok{false};
    std::string reason;
    std::string language;
    std::string code;
    std::vector<TracedLine> lines;
    std::vector<std::string> fragments_used;
    std::vector<std::string> unfilled;
    int repair_attempts{0};
    double confidence{0.0};
};

/// Motor de síntesis composicional (§6). Compone fragmentos de IR, verifica el
/// resultado con el adaptador del lenguaje y repara el fragmento culpable
/// cuando la verificación falla.
class CompositionalSynthesisEngine {
public:
    explicit CompositionalSynthesisEngine(Config config = default_config());

    /// Registra un fragmento reutilizable. Devuelve false si es inválido
    /// (sin id, sin patrón o con slots que no aparecen en el patrón).
    bool register_fragment(IRFragment fragment);

    /// Fragmentos disponibles, en orden de registro.
    [[nodiscard]] const std::vector<IRFragment>& fragments() const noexcept {
        return fragments_;
    }

    /// Busca fragmentos por semántica ("loop", "conditional", ...).
    [[nodiscard]] std::vector<const IRFragment*> fragments_of(const std::string& semantic) const;

    /// Compone un programa a partir de un plan de fragmentos. Cada entrada es
    /// (fragment_id, valores de slot). Los fragmentos se encadenan comprobando
    /// que las precondiciones de cada uno queden cubiertas por las salidas de
    /// los anteriores (§6.1).
    [[nodiscard]] SynthesisResult compose(
        const std::string& language,
        const std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>>& plan) const;

    /// Sintetiza desde una gramática enseñada, delegando la derivación en
    /// GrammarDeriver y la verificación en el adaptador del lenguaje.
    [[nodiscard]] SynthesisResult synthesize_from_grammar(
        const std::string& language, const Grammar& grammar, const std::string& intent,
        const std::vector<std::pair<std::string, std::string>>& values) const;

    /// Verifica sintaxis con el adaptador del lenguaje (§6.2). Devuelve
    /// nullopt si no hay adaptador para ese lenguaje.
    [[nodiscard]] std::optional<bool> verify(const std::string& language,
                                             const std::string& code) const;

    /// Repara un programa que no verifica (§6.3): localiza el fragmento cuya
    /// huella no aparece en el código verificado y lo sustituye por el
    /// fragmento alternativo del mismo semantic. Máximo `max_attempts`.
    [[nodiscard]] SynthesisResult repair(const SynthesisResult& failed, int max_attempts = 3) const;

private:
    [[nodiscard]] IRFragment instantiate(const IRFragment& fragment,
                                         const std::vector<std::pair<std::string, std::string>>& values,
                                         std::vector<std::string>& unfilled) const;

    Config config_;
    std::vector<IRFragment> fragments_;
    SemanticProgrammingEngine programming_;
};

}  // namespace nexus::domain
