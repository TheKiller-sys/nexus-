#pragma once

#include "lm/gru_lm.hpp"
#include "lm/tokenizer.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace nexus::lm {

struct TrainReport {
    double initialLoss{0.0};
    double finalLoss{0.0};
    double perplexity{0.0};
    std::size_t steps{0};
    std::size_t tokens{0};
};

struct SampleOptions {
    std::size_t maxTokens{40};
    double temperature{0.9};
    std::size_t topK{0};            ///< 0 = disabled
    double topP{0.95};              ///< 1.0 = disabled
    double repetitionPenalty{1.15}; ///< 1.0 = disabled
    std::uint64_t seed{1234};
};

/// Language model = tokenizer + neural network, with training and sampling.
///
/// This is what makes the system *generate* language instead of filling in a
/// template: the continuation comes from a GRU whose weights were fitted to a
/// corpus by gradient descent. The same model is what the web-acquisition loop
/// feeds, so what it reads becomes what it can say.
class LanguageModel {
public:
    LanguageModel() = default;
    explicit LanguageModel(Tokenizer tokenizer, LmConfig config = {}, std::uint64_t seed = 1337);

    [[nodiscard]] bool ready() const noexcept { return ready_; }
    [[nodiscard]] std::size_t vocab_size() const noexcept { return tokenizer_.size(); }
    [[nodiscard]] std::size_t parameter_count() const noexcept {
        return ready_ ? model_.parameter_count() : 0;
    }
    [[nodiscard]] std::uint64_t tokens_seen() const noexcept {
        return ready_ ? model_.tokens_seen() : 0;
    }
    [[nodiscard]] const Tokenizer& tokenizer() const noexcept { return tokenizer_; }

    /// Trains over `text`. `epochs` passes, `window` tokens per BPTT step,
    /// half-window stride. Returns what the loss did; `finalLoss` is a moving
    /// average over the last steps, not a single lucky batch.
    TrainReport train(const std::string& text, int epochs = 3, std::size_t window = 24,
                      std::size_t maxSteps = 4000);

    /// Generates a continuation for `prompt` (prompt included in the output).
    [[nodiscard]] std::string generate(const std::string& prompt,
                                       const SampleOptions& options = {}) const;

    /// exp(mean loss) over `text`. Lower is better; 1.0 is a perfect model.
    [[nodiscard]] double perplexity(const std::string& text, std::size_t window = 24) const;

    [[nodiscard]] std::string serialize() const;
    [[nodiscard]] static std::optional<LanguageModel> deserialize(const std::string& blob);

private:
    Tokenizer tokenizer_;
    NeuralLM model_;
    bool ready_{false};
};

}  // namespace nexus::lm
