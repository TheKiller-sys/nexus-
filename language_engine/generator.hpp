#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "cognitive_synthesis/synthesis.hpp"
#include "core/types.hpp"
#include "infrastructure/config.hpp"
#include "semantic_engine/semantic_engine.hpp"

#include <string>
#include <vector>

namespace nexus {

/// Options that control how a thought is verbalized.
struct GenerationOptions {
    std::size_t maxTokens{40};
    bool expressUncertainty{true};
    bool explain{false};        ///< include the reasoning chain
    bool concise{true};
    std::string register_{"neutral"};  ///< "neutral", "formal", "simple"
};

/// Turns cognitive structures back into natural language. This is the output
/// side of the language engine: it does not think, it verbalizes.
class LanguageGenerator {
public:
    explicit LanguageGenerator(AtomStore& store, Config config = default_config());

    /// Renders a thought as a sentence.
    [[nodiscard]] std::string realize(const Thought& thought,
                                      const GenerationOptions& options = {}) const;

    /// Renders a semantic frame back into text (used for paraphrase checks).
    [[nodiscard]] std::string realize_frame(const SemanticFrame& frame,
                                            const GenerationOptions& options = {}) const;

    /// Renders a single inference with its justification.
    [[nodiscard]] std::string realize_inference(const Inference& inference,
                                                const GenerationOptions& options = {}) const;

    /// Expresses a confidence level in words, calibrated to the value.
    [[nodiscard]] static std::string hedge(double confidence, bool formal);

private:
    AtomStore& store_;
    Config config_;
};

}  // namespace nexus
