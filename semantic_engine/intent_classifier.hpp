#pragma once

#include "semantic_engine/parser.hpp"

#include <string>
#include <vector>

namespace nexus {

/// Communicative intent behind an utterance. Drives which engines the
/// self-organizing layer activates.
enum class Intent {
    Unknown,
    Assertion,      ///< "el agua hierve a 100 grados"
    Question,       ///< "¿por qué hierve el agua?"
    Command,        ///< "explica la gravedad"
    Definition,     ///< "un perro es un animal"
    Comparison,     ///< "¿es mayor A que B?"
    CausalQuery,    ///< "¿qué causa X?"
    Prediction,     ///< "¿qué pasará si...?"
    Hypothesis,     ///< "¿y si...?"
    Greeting,
    Meta,           ///< question about the system itself
};

[[nodiscard]] const char* to_string(Intent intent) noexcept;

struct IntentResult {
    Intent intent{Intent::Unknown};
    double confidence{0.5};
    std::string rationale;
};

/// Classifies intent using surface cues: question marks, interrogative words,
/// imperative forms, definitional patterns ("X es un Y").
class IntentClassifier {
public:
    [[nodiscard]] IntentResult classify(const std::string& text,
                                        const ParsedSentence& parsed) const;
};

}  // namespace nexus
