#include "semantic_engine/parser.hpp"

#include <algorithm>

namespace nexus {

std::vector<int> ParsedSentence::children_of(int index) const {
    std::vector<int> out;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].head == index) out.push_back(static_cast<int>(i));
    }
    return out;
}

std::optional<int> ParsedSentence::first_child(int index, const std::string& deprel) const {
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].head == index && nodes[i].deprel == deprel) {
            return static_cast<int>(i);
        }
    }
    return std::nullopt;
}

std::vector<std::string> ParsedSentence::lemmas() const {
    std::vector<std::string> out;
    out.reserve(nodes.size());
    for (const auto& n : nodes) out.push_back(n.lemma);
    return out;
}

Parser::Parser(const Lexicon& lexicon) : lexicon_(lexicon) {}

ParsedSentence Parser::parse(const std::string& sentence) const {
    ParsedSentence out;
    out.raw = sentence;

    const auto tokens = tokenize(sentence);
    // Build nodes from non-whitespace tokens.
    std::vector<ParseNode> raw;
    for (const auto& t : tokens) {
        if (t.kind == TokenKind::Whitespace) continue;
        ParseNode n;
        n.text = t.text;
        if (t.kind == TokenKind::Punctuation) {
            n.pos = PartOfSpeech::Punctuation;
            n.lemma = t.text;
        } else if (t.kind == TokenKind::Number) {
            n.pos = PartOfSpeech::Number;
            n.lemma = t.text;
        } else {
            const LexEntry e = lexicon_.lookup(t.lower);
            n.pos = e.pos;
            n.lemma = e.lemma.empty() ? t.lower : e.lemma;
            n.negated = lexicon_.is_negation(t.lower);
        }
        raw.push_back(std::move(n));
    }

    if (raw.empty()) return out;

    // 1. Find root: first verb, else first noun, else first node.
    int root = -1;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (raw[i].pos == PartOfSpeech::Verb) {
            root = static_cast<int>(i);
            break;
        }
    }
    if (root < 0) {
        for (std::size_t i = 0; i < raw.size(); ++i) {
            if (raw[i].pos == PartOfSpeech::Noun) {
                root = static_cast<int>(i);
                break;
            }
        }
    }
    if (root < 0) root = 0;
    raw[root].deprel = "root";
    raw[root].head = -1;

    // 2. Subject: nearest noun/pronoun before the root.
    int subject = -1;
    for (int i = root - 1; i >= 0; --i) {
        if (raw[i].pos == PartOfSpeech::Noun || raw[i].pos == PartOfSpeech::Pronoun) {
            subject = i;
            break;
        }
    }
    if (subject >= 0) {
        raw[subject].head = root;
        raw[subject].deprel = "nsubj";
    }

    // 3. Objects and prepositional attachments after the root.
    int lastObject = -1;
    for (std::size_t i = static_cast<std::size_t>(root) + 1; i < raw.size(); ++i) {
        auto& n = raw[i];
        if (n.pos == PartOfSpeech::Punctuation) {
            n.head = root;
            n.deprel = "punct";
            continue;
        }
        if (n.pos == PartOfSpeech::Preposition) {
            // Attach to last object if any, otherwise to root.
            n.head = lastObject >= 0 ? lastObject : root;
            n.deprel = "prep";
            // The next noun becomes the prepositional object.
            if (i + 1 < raw.size() &&
                (raw[i + 1].pos == PartOfSpeech::Noun || raw[i + 1].pos == PartOfSpeech::Pronoun)) {
                raw[i + 1].head = static_cast<int>(i);
                raw[i + 1].deprel = "pobj";
                ++i;
            }
            continue;
        }
        if (n.pos == PartOfSpeech::Noun || n.pos == PartOfSpeech::Pronoun ||
            n.pos == PartOfSpeech::Number) {
            n.head = root;
            n.deprel = "dobj";
            lastObject = static_cast<int>(i);
            continue;
        }
        if (n.pos == PartOfSpeech::Adjective) {
            // Attach to the nearest preceding noun.
            int target = -1;
            for (int j = static_cast<int>(i) - 1; j >= 0; --j) {
                if (raw[j].pos == PartOfSpeech::Noun) {
                    target = j;
                    break;
                }
            }
            n.head = target >= 0 ? target : root;
            n.deprel = "amod";
            continue;
        }
        if (n.pos == PartOfSpeech::Adverb) {
            n.head = root;
            n.deprel = "advmod";
            continue;
        }
        if (n.pos == PartOfSpeech::Conjunction) {
            n.head = root;
            n.deprel = "cc";
            continue;
        }
        if (n.pos == PartOfSpeech::Determiner) {
            // Attach to next noun if present.
            int target = -1;
            for (std::size_t j = i + 1; j < raw.size(); ++j) {
                if (raw[j].pos == PartOfSpeech::Noun) {
                    target = static_cast<int>(j);
                    break;
                }
            }
            n.head = target >= 0 ? target : root;
            n.deprel = "det";
            continue;
        }
        n.head = root;
        n.deprel = "dep";
    }

    // 4. Left-side modifiers of the subject.
    if (subject >= 0) {
        for (int i = subject - 1; i >= 0; --i) {
            if (raw[i].pos == PartOfSpeech::Adjective) {
                raw[i].head = subject;
                raw[i].deprel = "amod";
            } else if (raw[i].pos == PartOfSpeech::Determiner) {
                raw[i].head = subject;
                raw[i].deprel = "det";
            } else if (raw[i].pos == PartOfSpeech::Adverb) {
                raw[i].head = root;
                raw[i].deprel = "advmod";
            }
        }
    }

    out.nodes = std::move(raw);
    out.root = root;
    return out;
}

}  // namespace nexus
