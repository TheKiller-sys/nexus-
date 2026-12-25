#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "domain_knowledge/code_pattern.hpp"
#include "domain_knowledge/code_synthesizer.hpp"
#include "domain_knowledge/corpus.hpp"
#include "domain_knowledge/domain_ontology.hpp"
#include "domain_knowledge/error_pattern.hpp"
#include "domain_knowledge/intent_mapper.hpp"
#include "domain_knowledge/language_grammar.hpp"

namespace nexus::domain {

// Estado agregado del conocimiento de dominio: corpus de patrones, ontología,
// errores conocidos y el mapeador intención->patrón. Es lo que el CLI y el
// sintetizador consumen.
class DomainKnowledge {
  public:
    DomainKnowledge();

    // Carga un proyecto y acumula patrones/errores. Devuelve el informe.
    CorpusReport ingest(const std::string& project, const std::string& root,
                        std::size_t maxFiles = 0);

    // Genera código para una intención. Devuelve el resultado con trazabilidad.
    GenerationResult generate(const std::string& intent, Competence competence,
                              const std::string& language,
                              const std::vector<std::pair<std::string, std::string>>& values) const;

    // Aprende del resultado: refuerza o debilita el mapeo usado.
    void feedback(const std::string& intent, const std::string& pattern_id, bool accepted);

    // Diagnostica un log de build/typecheck y devuelve los patrones de error.
    std::vector<ErrorPattern> diagnose(const std::string& log) const;

    // Enseña una gramática formal. A partir de aquí, `generate` puede derivar
    // código para un lenguaje que nunca apareció en el corpus.
    void learn_grammar(const std::string& name, const std::string& rules_text);

    // Deriva un programa desde una gramática enseñada, sin corpus.
    DerivedProgram derive_from_grammar(
        const std::string& grammar_name, const std::string& intent,
        const std::vector<std::pair<std::string, std::string>>& values) const;

    const std::vector<Grammar>& grammars() const { return grammars_; }

    // Nombre de la primera gramática enseñada, o cadena vacía si no hay ninguna.
    // El despacho de síntesis la usa cuando la petición no nombra un lenguaje.
    std::string first_grammar_name() const {
        return grammars_.empty() ? std::string{} : grammars_.front().name;
    }

    // Devuelve una gramática enseñada por nombre. Si no existe, devuelve una
    // gramática vacía (valid() == false) en vez de lanzar.
    Grammar grammar(const std::string& name) const {
        for (const auto& g : grammars_) {
            if (g.name == name) return g;
        }
        return Grammar{};
    }

    // Resumen legible del conocimiento acumulado.
    std::string summary() const;

    const std::vector<CodePattern>& patterns() const { return patterns_; }
    const std::vector<ErrorPattern>& errors() const { return errors_; }
    const DomainOntology& ontology() const { return ontology_; }
    const IntentMapper& mapper() const { return mapper_; }
    const std::vector<CorpusReport>& reports() const { return reports_; }

    // Serializa el corpus aprendido (patrones + errores + mapeos) a texto plano.
    // Formato propio, versionado, tolerante a líneas corruptas.
    std::string serialize() const;

    // Carga lo producido por serialize(). Devuelve false si la cabecera no casa.
    bool deserialize(const std::string& data);

  private:
    std::vector<CodePattern> patterns_;
    std::vector<ErrorPattern> errors_;
    DomainOntology ontology_;
    IntentMapper mapper_;
    std::vector<CorpusReport> reports_;
    std::vector<Grammar> grammars_;
};

// Formatea un patrón de código para mostrarlo por consola.
std::string format_pattern(const CodePattern& p);

// Formatea un patrón de error para mostrarlo por consola.
std::string format_error(const ErrorPattern& e);

}  // namespace nexus::domain
