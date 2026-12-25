#pragma once

// ---------------------------------------------------------------------------
// NEXUS Evaluation — Independent verifiers (Fase E0)
//
// These verifiers are DELIBERATELY independent from the cognitive core.
// They do not use AtomStore, DeductiveReasoner, SchemaStore or any other
// NEXUS subsystem. If they shared code with the system under evaluation,
// they would verify nothing.
//
// Each verifier receives an artifact plus a specification and returns a
// verdict. No side effects, no global state.
// ---------------------------------------------------------------------------

#include <string>
#include <vector>

namespace nexus::evaluation {

/// Outcome of verifying a single artifact against a specification.
struct VerificationResult {
    bool valid = false;
    std::string reason;
    std::vector<std::string> violations;

    static VerificationResult pass(std::string why = {});
    static VerificationResult fail(std::string why,
                                   std::vector<std::string> violations = {});
};

/// Base interface. Every concrete verifier is stateless and side-effect free.
class Verifier {
public:
    virtual ~Verifier() = default;
    [[nodiscard]] virtual std::string name() const = 0;
    [[nodiscard]] virtual VerificationResult verify(
        const std::string& artifact, const std::string& spec) const = 0;
};

// ---------------------------------------------------------------------------
// SyntaxVerifier — checks that generated source is syntactically well formed.
//
// Does NOT invoke an external compiler (that would require spawning a process
// from the evaluation layer). Instead it performs a structural analysis that
// catches the failure modes NEXUS can actually produce: unbalanced delimiters,
// unterminated strings, unterminated comments, dangling else, empty bodies.
// ---------------------------------------------------------------------------
class SyntaxVerifier : public Verifier {
public:
    [[nodiscard]] std::string name() const override { return "syntax"; }
    [[nodiscard]] VerificationResult verify(const std::string& artifact,
                                            const std::string& spec) const override;
};

// ---------------------------------------------------------------------------
// RuleVerifier — given a rule and a set of ground facts, checks that the
// consequent follows from the antecedents. Spec format: one fact per line,
// "antecedent1,antecedent2=>consequent". The artifact is the claimed
// conclusion. Verifies modus ponens, not NEXUS's reasoning.
// ---------------------------------------------------------------------------
class RuleVerifier : public Verifier {
public:
    [[nodiscard]] std::string name() const override { return "rule"; }
    [[nodiscard]] VerificationResult verify(const std::string& artifact,
                                            const std::string& spec) const override;
};

// ---------------------------------------------------------------------------
// SchemaVerifier — checks that a schema has the mandatory slots and that no
// slot is empty. Spec lists required slot names, comma separated.
// ---------------------------------------------------------------------------
class SchemaVerifier : public Verifier {
public:
    [[nodiscard]] std::string name() const override { return "schema"; }
    [[nodiscard]] VerificationResult verify(const std::string& artifact,
                                            const std::string& spec) const override;
};

// ---------------------------------------------------------------------------
// ProjectionVerifier — checks that a projection does not claim more than the
// source schema supports. Spec format:
//   "source_confidence=0.8;projection_confidence=0.7;differences=2"
// Fails when projection_confidence >= source_confidence (a projection is
// always a hypothesis) or when confidence is high with zero differences.
// ---------------------------------------------------------------------------
class ProjectionVerifier : public Verifier {
public:
    [[nodiscard]] std::string name() const override { return "projection"; }
    [[nodiscard]] VerificationResult verify(const std::string& artifact,
                                            const std::string& spec) const override;
};

// ---------------------------------------------------------------------------
// ContainsVerifier — checks that every comma separated term in the spec
// appears in the artifact, case insensitively. Used for tasks whose correct
// answer is a set of required terms rather than a formal structure.
// ---------------------------------------------------------------------------
class ContainsVerifier : public Verifier {
public:
    [[nodiscard]] std::string name() const override { return "contains"; }
    [[nodiscard]] VerificationResult verify(const std::string& artifact,
                                            const std::string& spec) const override;
};

// ---------------------------------------------------------------------------
// AetherLangVerifier — runs the artifact as an AetherLang program with the
// independent interpreter and checks that its output equals the spec.
//
// This is the decisive verifier for Fase E5: the artifact is a program the
// system under evaluation produced, and the verdict comes from executing it,
// not from inspecting its text. Spec is the expected output, compared after
// trimming trailing whitespace on each line.
// ---------------------------------------------------------------------------
class AetherLangVerifier : public Verifier {
public:
    [[nodiscard]] std::string name() const override { return "aetherlang"; }
    [[nodiscard]] VerificationResult verify(const std::string& artifact,
                                            const std::string& spec) const override;
};

// ---------------------------------------------------------------------------
// SemanticVerifier — verifica la PROPIEDAD de la respuesta, no la presencia de
// tokens como substring. Spec format:
//
//   "+term1|+term2|!forbidden1|!forbidden2"
//
//   +term  : debe aparecer como palabra completa (frontera de palabra).
//   !term  : NO debe aparecer como palabra completa.
//   term   : sin prefijo equivale a +term (compatibilidad).
//
// Diferencias con ContainsVerifier:
//   - ContainsVerifier acepta "animal" dentro de "animales" o "animalario".
//     SemanticVerifier exige frontera de palabra.
//   - ContainsVerifier no puede expresar negaciones; SemanticVerifier sí.
//   - ContainsVerifier valida artefactos que son marcadores de error
//     ("<solver: ...>"). SemanticVerifier los rechaza siempre: un marcador
//     significa que el motor no produjo respuesta.
//
// Sigue siendo independiente del núcleo cognitivo: no usa AtomStore ni ningún
// otro subsistema. Compara texto normalizado contra una especificación.
// ---------------------------------------------------------------------------
class SemanticVerifier : public Verifier {
public:
    [[nodiscard]] std::string name() const override { return "semantic"; }
    [[nodiscard]] VerificationResult verify(const std::string& artifact,
                                            const std::string& spec) const override;
};

// ---------------------------------------------------------------------------
// PertinenceVerifier — verifica que la respuesta CONTESTA la pregunta, no que
// simplemente contenga los terminos. Cierra el hueco que SemanticVerifier deja
// abierto: un eco ("animal es ser vivo; animal es vivo; animal es vivo.") pasa
// el chequeo de presencia pero no responde "que es un ser vivo".
//
// Spec format:  "<pregunta>||<sujeto>=> <predicado>[|<sujeto2>=> <predicado2>]..."
//
//   Cada requisito tiene la forma "SUJETO=> PREDICADO". La respuesta debe
//   contener una oracion donde SUJETO y PREDICADO aparezcan ligados: o bien
//   como "<sujeto> es <predicado>", o como "<sujeto> <predicado>" en orden, o
//   como "<predicado> es <sujeto>" (respuesta invertida de definicion).
//
//   El sujeto de la pregunta se extrae del texto entre "que es" / "que son" /
//   "que tienen en comun" / "es un" / "es una". Si la pregunta no tiene sujeto
//   reconocible, el requisito se evalua solo por la presencia del predicado.
//
// Diferencias con SemanticVerifier:
//   - SemanticVerifier acepta cualquier respuesta que contenga los terminos,
//     incluso si son hechos sueltos separados por ';'.
//   - PertinenceVerifier exige que sujeto y predicado esten LIGADOS en la
//     misma oracion. Un eco de hechos sueltos falla.
//   - PertinenceVerifier penaliza respuestas que solo repiten la pregunta.
// ---------------------------------------------------------------------------
class PertinenceVerifier : public Verifier {
public:
    [[nodiscard]] std::string name() const override { return "pertinence"; }
    [[nodiscard]] VerificationResult verify(const std::string& artifact,
                                            const std::string& spec) const override;
};

}  // namespace nexus::evaluation
