#include "lm/tokenizer.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <unordered_map>

namespace nexus::lm {

namespace {

bool is_punct(char c) {
    return c == '.' || c == ',' || c == ';' || c == ':' || c == '!' || c == '?' || c == '(' ||
           c == ')' || c == '[' || c == ']' || c == '{' || c == '}' || c == '"' || c == '\'' ||
           c == '-' || c == '/' || c == '*' || c == '+' || c == '=' || c == '<' || c == '>' ||
           c == '%' || c == '|' || c == '_' || c == '#';
}

}  // namespace

Tokenizer::Tokenizer() {
    tokens_ = {"<bos>", "<eos>", "<unk>"};
    rebuild_index();
}

void Tokenizer::rebuild_index() {
    ids_.clear();
    for (std::size_t i = 0; i < tokens_.size(); ++i) ids_[tokens_[i]] = static_cast<int>(i);
}

std::vector<std::string> Tokenizer::split(const std::string& text) {
    std::vector<std::string> out;
    std::string cur;
    auto flush = [&]() {
        if (!cur.empty()) {
            out.push_back(cur);
            cur.clear();
        }
    };

    for (std::size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (std::isspace(c)) {
            flush();
            continue;
        }
        if (c >= 0x80) {
            // Keep the UTF-8 sequence together inside the current word.
            cur.push_back(text[i]);
            continue;
        }
        if (is_punct(static_cast<char>(c))) {
            flush();
            out.push_back(std::string(1, static_cast<char>(c)));
            continue;
        }
        cur.push_back(static_cast<char>(std::tolower(c)));
    }
    flush();
    return out;
}

void Tokenizer::fit(const std::string& text, std::size_t maxVocab, std::size_t minFreq) {
    std::unordered_map<std::string, std::size_t> freq;
    const std::vector<std::string> toks = split(text);
    corpusTokens_ = toks.size();
    for (const std::string& t : toks) ++freq[t];

    std::vector<std::pair<std::size_t, std::string>> ordered;
    ordered.reserve(freq.size());
    for (const auto& [tok, count] : freq) {
        if (count >= minFreq) ordered.emplace_back(count, tok);
    }
    std::sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) {
        if (a.first != b.first) return a.first > b.first;
        return a.second < b.second;
    });

    tokens_.clear();
    tokens_ = {"<bos>", "<eos>", "<unk>"};
    const std::size_t limit = std::min(maxVocab, ordered.size());
    for (std::size_t i = 0; i < limit; ++i) tokens_.push_back(ordered[i].second);
    rebuild_index();
}

int Tokenizer::id_of(const std::string& token) const {
    const auto it = ids_.find(token);
    return it == ids_.end() ? kUNK : it->second;
}

std::vector<int> Tokenizer::encode(const std::string& text, bool addBos, bool addEos) const {
    std::vector<int> ids;
    const std::vector<std::string> toks = split(text);
    ids.reserve(toks.size() + 2);
    if (addBos) ids.push_back(kBOS);
    for (const std::string& t : toks) ids.push_back(id_of(t));
    if (addEos) ids.push_back(kEOS);
    return ids;
}

std::string Tokenizer::token(int id) const {
    if (id < 0 || static_cast<std::size_t>(id) >= tokens_.size()) return "<unk>";
    return tokens_[static_cast<std::size_t>(id)];
}

std::string Tokenizer::decode(const std::vector<int>& ids) const {
    std::string out;
    int previous = -1;
    for (int id : ids) {
        if (id == kBOS) { previous = id; continue; }
        if (id == kEOS) break;
        const std::string t = token(id);
        if (t == "<unk>") { previous = id; continue; }
        const bool punct = t.size() == 1 && is_punct(t[0]);
        const bool previousPunct =
            previous >= 0 && previous != kBOS &&
            static_cast<std::size_t>(previous) < tokens_.size() &&
            token(previous).size() == 1 && is_punct(token(previous)[0]);
        const bool openBracket = t == "(" || t == "[" || t == "{";
        if (!out.empty() && !punct && !previousPunct) out.push_back(' ');
        else if (!out.empty() && punct && !previousPunct && t != "." && t != "," && t != ";" &&
                 t != ":" && t != "!" && t != "?" && t != ")" && t != "]" && t != "}" && !openBracket)
            out.push_back(' ');
        out += t;
        previous = id;
    }
    return out;
}

std::string Tokenizer::serialize() const {
    std::string out = "NXTOK1\n";
    out += std::to_string(corpusTokens_) + "\n";
    out += std::to_string(tokens_.size()) + "\n";
    for (const std::string& t : tokens_) {
        out += std::to_string(t.size()) + ":";
        out += t;
        out += "\n";
    }
    return out;
}

Tokenizer Tokenizer::deserialize(const std::string& blob) {
    Tokenizer tok;
    tok.tokens_.clear();
    std::size_t pos = blob.find('\n');
    if (pos == std::string::npos) return Tokenizer();
    ++pos;  // skip magic line

    auto read_line = [&](std::string& line) -> bool {
        const std::size_t end = blob.find('\n', pos);
        if (end == std::string::npos) return false;
        line = blob.substr(pos, end - pos);
        pos = end + 1;
        return true;
    };

    std::string line;
    if (!read_line(line)) return Tokenizer();
    tok.corpusTokens_ = static_cast<std::size_t>(std::strtoull(line.c_str(), nullptr, 10));
    if (!read_line(line)) return Tokenizer();
    const std::size_t count = static_cast<std::size_t>(std::strtoull(line.c_str(), nullptr, 10));

    for (std::size_t i = 0; i < count; ++i) {
        if (!read_line(line)) return Tokenizer();
        const std::size_t colon = line.find(':');
        if (colon == std::string::npos) return Tokenizer();
        const std::size_t len = static_cast<std::size_t>(std::strtoull(line.c_str(), nullptr, 10));
        std::string word = line.substr(colon + 1);
        if (word.size() != len) return Tokenizer();
        tok.tokens_.push_back(std::move(word));
    }
    if (tok.tokens_.size() < 3) return Tokenizer();
    tok.rebuild_index();
    return tok;
}

}  // namespace nexus::lm
