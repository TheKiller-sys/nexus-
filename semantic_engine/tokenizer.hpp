#pragma once

#include <string>
#include <vector>

namespace nexus {

enum class TokenKind {
    Word,
    Number,
    Punctuation,
    Whitespace,
    Unknown,
};

struct Token {
    std::string text;
    std::string lower;
    TokenKind kind{TokenKind::Word};
    std::size_t position{0};
};

/// Splits raw UTF-8 text into tokens. Deliberately simple: no external
/// tokenizer dependency, no subword vocabulary. Words are maximal runs of
/// letters/digits, punctuation is emitted separately.
std::vector<Token> tokenize(const std::string& text);

/// Splits text into sentences using ., !, ? and paragraph breaks.
std::vector<std::string> split_sentences(const std::string& text);

}  // namespace nexus
