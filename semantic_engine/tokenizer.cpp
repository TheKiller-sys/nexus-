#include "semantic_engine/tokenizer.hpp"

#include "cognitive_atoms/concept.hpp"

#include <cctype>

namespace nexus {
namespace {

bool is_word_char(unsigned char c) {
    return std::isalnum(c) || c >= 0x80 || c == '_' || c == '-' || c == '\'';
}

bool is_punct(unsigned char c) {
    switch (c) {
        case '.':
        case ',':
        case ';':
        case ':':
        case '!':
        case '?':
        case '(':
        case ')':
        case '"':
        case '/':
        case '[':
        case ']':
        case '{':
        case '}':
            return true;
        default:
            return false;
    }
}

}  // namespace

std::vector<Token> tokenize(const std::string& text) {
    std::vector<Token> tokens;
    std::size_t i = 0;
    while (i < text.size()) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        const std::size_t start = i;

        if (std::isspace(c)) {
            while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) ++i;
            Token t;
            t.text = text.substr(start, i - start);
            t.lower = " ";
            t.kind = TokenKind::Whitespace;
            t.position = start;
            tokens.push_back(std::move(t));
            continue;
        }

        if (std::isdigit(c)) {
            while (i < text.size() &&
                   (std::isdigit(static_cast<unsigned char>(text[i])) || text[i] == '.' ||
                    text[i] == ',')) {
                ++i;
            }
            Token t;
            t.text = text.substr(start, i - start);
            t.lower = t.text;
            t.kind = TokenKind::Number;
            t.position = start;
            tokens.push_back(std::move(t));
            continue;
        }

        if (is_word_char(c)) {
            while (i < text.size() && is_word_char(static_cast<unsigned char>(text[i]))) ++i;
            Token t;
            t.text = text.substr(start, i - start);
            t.lower = canonicalize(t.text);
            t.kind = TokenKind::Word;
            t.position = start;
            tokens.push_back(std::move(t));
            continue;
        }

        if (is_punct(c)) {
            ++i;
            Token t;
            t.text = text.substr(start, 1);
            t.lower = t.text;
            t.kind = TokenKind::Punctuation;
            t.position = start;
            tokens.push_back(std::move(t));
            continue;
        }

        ++i;
        Token t;
        t.text = text.substr(start, i - start);
        t.lower = t.text;
        t.kind = TokenKind::Unknown;
        t.position = start;
        tokens.push_back(std::move(t));
    }
    return tokens;
}

std::vector<std::string> split_sentences(const std::string& text) {
    std::vector<std::string> out;
    std::string current;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        current.push_back(c);
        if (c == '.' || c == '!' || c == '?') {
            // Consume repeated terminators.
            while (i + 1 < text.size() && (text[i + 1] == '.' || text[i + 1] == '!' ||
                                           text[i + 1] == '?')) {
                current.push_back(text[++i]);
            }
            if (!current.empty()) out.push_back(current);
            current.clear();
        } else if (c == '\n') {
            if (!current.empty()) out.push_back(current);
            current.clear();
        }
    }
    if (!current.empty()) out.push_back(current);

    // Trim and drop empties.
    std::vector<std::string> cleaned;
    for (auto& s : out) {
        std::size_t b = 0;
        while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
        std::size_t e = s.size();
        while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
        if (e > b) cleaned.push_back(s.substr(b, e - b));
    }
    return cleaned;
}

}  // namespace nexus
