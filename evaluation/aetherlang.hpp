#pragma once

// ---------------------------------------------------------------------------
// NEXUS Evaluation — Artificial language (Fase E5)
//
// AetherLang: a tiny imperative language with its own syntax and semantics.
// It exists so NEXUS can be evaluated on rules it has never seen in any
// training corpus. The interpreter is deliberately independent from the
// cognitive core: it shares no code with Nexus.
//
// Grammar (line oriented):
//   let <name> = <expr>
//   print <expr>
//   if <cond> { ... } else { ... }
//   repeat <n> { ... }
//
// Expressions: integers, identifiers, + - * /, comparisons == < >, and
// boolean and/or/not. Values are integers; booleans are 0/1.
// ---------------------------------------------------------------------------

#include <map>
#include <string>
#include <vector>

namespace nexus::evaluation {

struct InterpreterResult {
    bool ok = false;
    std::string error;
    std::vector<std::string> output;   // lines produced by `print`
    std::map<std::string, long long> final_env;
};

/// Interprets an AetherLang program. Returns the printed lines or an error
/// with the offending line number.
class AetherLangInterpreter {
public:
    [[nodiscard]] InterpreterResult run(const std::string& program) const;

    /// The rule sheet handed to NEXUS during teaching. Pure grammar and
    /// semantics: no example program that solves any evaluation task.
    [[nodiscard]] static std::string rule_sheet();
};

}  // namespace nexus::evaluation
