#include "language_engine/language_engine.hpp"

#include "infrastructure/clock.hpp"

#include <algorithm>
#include <cctype>
#include <unordered_set>

namespace nexus {

LanguageEngine::LanguageEngine(AtomStore& store, SemanticEngine& semantic, Config config)
    : store_(store), semantic_(semantic), config_(std::move(config)) {
    options_.maxTokens =
        static_cast<std::size_t>(config_.get_int("language.max_sentence_tokens", 40));
    options_.register_ = "neutral";
}

SemanticFrame LanguageEngine::understand(const std::string& text) {
    return semantic_.interpret(text);
}

std::string LanguageEngine::express(const Thought& thought,
                                    const GenerationOptions& options) const {
    LanguageGenerator generator(store_, config_);
    return generator.realize(thought, options.maxTokens ? options : options_);
}

void LanguageEngine::record_turn(Turn turn) {
    turn.timestampMs = now_ms();

    // Update focus: the entities of the latest turn come first.
    std::vector<ConceptId> newFocus;
    for (auto c : turn.frame.entities) newFocus.push_back(c);
    if (turn.frame.agent) newFocus.push_back(*turn.frame.agent);
    if (turn.frame.patient) newFocus.push_back(*turn.frame.patient);

    std::unordered_set<std::uint64_t> seen;
    std::vector<ConceptId> merged;
    for (auto c : newFocus) {
        if (!c.valid()) continue;
        if (seen.insert(c.value()).second) merged.push_back(c);
    }
    for (auto c : focus_) {
        if (seen.insert(c.value()).second) merged.push_back(c);
    }
    if (merged.size() > 16) merged.resize(16);
    focus_ = std::move(merged);

    history_.push_back(std::move(turn));
    if (history_.size() > kMaxHistory) {
        history_.erase(history_.begin(), history_.begin() + 50);
    }
}

std::vector<ConceptId> LanguageEngine::focus() const {
    return focus_;
}

std::optional<ConceptId> LanguageEngine::resolve_pronoun(const std::string& pronoun) const {
    const std::string p = canonicalize(pronoun);
    if (p.empty()) return std::nullopt;

    // "eso"/"esto" refer to the most recent concept.
    if (p == "eso" || p == "esto" || p == "aquello" || p == "el" || p == "ella") {
        if (!focus_.empty()) return focus_.front();
        return std::nullopt;
    }
    if (p == "ellos" || p == "ellas") {
        if (focus_.size() > 1) return focus_[1];
        return std::nullopt;
    }
    return std::nullopt;
}

bool LanguageEngine::refers_to_previous(const SemanticFrame& frame) const {
    if (history_.empty()) return false;
    // A frame the semantic engine flagged as anaphoric has no content of its
    // own: it can only be understood against the previous turn.
    if (frame.anaphoric) return true;
    if (frame.entities.empty() && !frame.agent && !frame.patient) return true;

    // A frame that shares no concept with the last turn but has very few
    // concepts is likely a follow-up referring to previous context.
    if (frame.entities.size() <= 1) {
        const auto& last = history_.back().frame;
        std::unordered_set<std::uint64_t> lastConcepts;
        for (auto c : last.entities) lastConcepts.insert(c.value());
        for (auto c : frame.entities) {
            if (lastConcepts.count(c.value())) return true;
        }
        return true;
    }
    return false;
}

void LanguageEngine::adapt_register(const std::string& userText) {
    // Measure average word length as a crude proxy for formality.
    std::size_t letters = 0;
    std::size_t words = 0;
    bool inWord = false;
    for (char c : userText) {
        if (std::isalpha(static_cast<unsigned char>(c))) {
            ++letters;
            if (!inWord) {
                ++words;
                inWord = true;
            }
        } else {
            inWord = false;
        }
    }
    if (words == 0) return;
    const double avg = static_cast<double>(letters) / static_cast<double>(words);

    // Formality is signalled by long words AND a long utterance. The previous
    // threshold (avg > 6.0) missed clearly formal Spanish text whose average
    // word length sits around 5.9 because of short connectors ("que", "una").
    if ((avg >= 5.5 && userText.size() > 80) || userText.size() > 160) {
        options_.register_ = "formal";
        options_.concise = false;
    } else if (avg < 4.5 && userText.size() < 40) {
        options_.register_ = "simple";
        options_.concise = true;
    } else {
        options_.register_ = "neutral";
        options_.concise = true;
    }
}

}  // namespace nexus
