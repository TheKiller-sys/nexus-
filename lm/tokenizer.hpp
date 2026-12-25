#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace nexus::lm {

/// Word-level vocabulary with fixed control tokens.
///
/// Tokens are lowercased ASCII, punctuation and digits are split off as their
/// own tokens, and accented UTF-8 sequences are left untouched. Unknown words
/// map to UNK, which the model learns to predict from context — that is how a
/// word it has never seen still gets a plausible continuation.
class Tokenizer {
public:
    static constexpr int kBOS = 0;
    static constexpr int kEOS = 1;
    static constexpr int kUNK = 2;

    Tokenizer();

    /// Builds the vocabulary from `text`, keeping up to `maxVocab` tokens that
    /// appear at least `minFreq` times. Control tokens are always present.
    void fit(const std::string& text, std::size_t maxVocab = 4000, std::size_t minFreq = 2);

    [[nodiscard]] std::vector<int> encode(const std::string& text, bool addBos = true,
                                          bool addEos = true) const;
    [[nodiscard]] std::string decode(const std::vector<int>& ids) const;
    [[nodiscard]] std::string token(int id) const;
    [[nodiscard]] int id_of(const std::string& token) const;
    [[nodiscard]] std::size_t size() const noexcept { return tokens_.size(); }

    /// Splits text into the token strings the vocabulary is built from.
    [[nodiscard]] static std::vector<std::string> split(const std::string& text);

    [[nodiscard]] std::string serialize() const;
    static Tokenizer deserialize(const std::string& blob);

    [[nodiscard]] std::size_t corpus_tokens() const noexcept { return corpusTokens_; }

private:
    std::vector<std::string> tokens_;
    std::unordered_map<std::string, int> ids_;
    std::size_t corpusTokens_{0};

    void rebuild_index();
};

}  // namespace nexus::lm
