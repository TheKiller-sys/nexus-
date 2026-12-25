#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace nexus::domain {

// Una producción de una gramática formal enseñada a NEXUS.
// `lhs` es el no-terminal, `rhs` la expansión. Si `rhs` contiene no-terminales
// (marcados con <...>) la producción es compuesta; si no, es terminal.
struct GrammarProduction {
    std::string id;                       // "if", "repeat", "print"
    std::string lhs;                      // "statement"
    std::string rhs;                      // "if <cond> { <block> }"
    std::string semantic;                 // "conditional", "loop", "output"
    std::vector<std::string> triggers;    // palabras que activan esta producción
    std::vector<std::string> slots;       // no-terminales en rhs
    std::size_t support = 0;
    double confidence = 0.5;
};

// Una gramática completa: conjunto de producciones + terminales.
struct Grammar {
    std::string name;                     // "aetherlang"
    std::vector<GrammarProduction> productions;
    std::vector<std::string> terminals;   // "print", "let", "if", "{", "}"
    std::vector<std::string> operators;   // "+", "-", "*", "/", "==", "<", ">"

    bool valid() const { return !name.empty() && !productions.empty(); }

    // Busca producciones cuyo semantic o triggers casen con la intención.
    std::vector<GrammarProduction> match(const std::string& intent) const;

    // Devuelve la producción con ese id, o nullptr.
    const GrammarProduction* find(const std::string& id) const;
};

// Convierte una gramática enseñada en texto plano a Grammar.
// Formato por línea: `id | lhs | rhs | semantic | trigger1,trigger2`
class GrammarParser {
  public:
    static Grammar parse(const std::string& name, const std::string& text);
};

// Deriva un programa desde una gramática, sin corpus, sin ejemplos previos.
// Expande producciones hasta terminales sustituyendo los slots con los valores
// que el frame semántico haya resuelto.
struct DerivedProgram {
    bool ok = false;
    std::string reason;
    std::string code;
    std::vector<std::string> productions_used;
    std::vector<std::string> unfilled_slots;
    double confidence = 0.0;
};

class GrammarDeriver {
  public:
    // Deriva un programa para `intent` en la gramática `g`.
    // `values` mapea nombre de slot -> valor concreto.
    static DerivedProgram derive(const Grammar& g, const std::string& intent,
                                 const std::vector<std::pair<std::string, std::string>>& values);

    // Expande una producción concreta. `intent` es el texto del que se extraen
    // los valores de los slots cuando no vienen en `values`.
    static DerivedProgram expand(const Grammar& g, const GrammarProduction& p,
                                 const std::string& intent,
                                 const std::vector<std::pair<std::string, std::string>>& values);
};

}  // namespace nexus::domain
