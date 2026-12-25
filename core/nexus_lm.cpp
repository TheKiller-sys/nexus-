#include "core/nexus.hpp"

#include "cognitive_atoms/concept.hpp"
#include "lm/lm_store.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace nexus {

// ---------------------------------------------------------------------------
// Modelo de lenguaje neuronal
// ---------------------------------------------------------------------------

void Nexus::lm_configure(int dim, int hidden, double learningRate) {
    if (lm_.ready()) return;  // ya entrenado: la configuración no se cambia
    lm::LmConfig cfg;
    cfg.dim = std::max(2, dim);
    cfg.hidden = std::max(2, hidden);
    cfg.learningRate = learningRate;
    lm_ = lm::LanguageModel(lm_.tokenizer(), cfg, 1337);
}

lm::TrainReport Nexus::lm_train(const std::string& text, int epochs, std::size_t window,
                               std::size_t maxSteps) {
    lm::TrainReport empty;
    if (text.empty()) return empty;

    // Everything the system reads is kept (bounded) so the vocabulary can be
    // rebuilt from the whole corpus, not just the sentence that happened to
    // arrive first.
    constexpr std::size_t kMaxCorpusChars = 2 * 1024 * 1024;
    if (lmCorpus_.size() < kMaxCorpusChars) {
        lmCorpus_ += text;
        lmCorpus_ += "\n";
        if (lmCorpus_.size() > kMaxCorpusChars) lmCorpus_.resize(kMaxCorpusChars);
    }

    bool rebuild = !lm_.ready();
    if (!rebuild) {
        // If the new text is mostly unknown words, the vocabulary is too narrow:
        // rebuild it from the accumulated corpus instead of feeding UNK forever.
        const std::vector<int> ids = lm_.tokenizer().encode(text, false, false);
        std::size_t unknown = 0;
        for (int id : ids) {
            if (id == lm::Tokenizer::kUNK) ++unknown;
        }
        if (ids.size() > 40 && unknown * 5 > ids.size()) rebuild = true;
    }

    if (rebuild) {
        lm::Tokenizer tokenizer;
        tokenizer.fit(lmCorpus_, 4000, 2);
        if (tokenizer.size() < 4) return empty;
        lm::LmConfig cfg;
        cfg.dim = 32;
        cfg.hidden = 64;
        cfg.learningRate = 0.05;
        lm_ = lm::LanguageModel(std::move(tokenizer), cfg, 1337);
    }

    // After a rebuild the model is untrained: it needs the whole corpus, not
    // only the last text. Otherwise the new text alone is what it learns from.
    const std::string& trainingText = rebuild ? lmCorpus_ : text;
    const lm::TrainReport report = lm_.train(trainingText, epochs, window, maxSteps);
    lmLastPerplexity_ = report.perplexity;
    return report;
}

std::string Nexus::lm_generate(const std::string& prompt,
                               const lm::SampleOptions& options) const {
    if (!lm_.ready()) return {};
    return lm_.generate(prompt, options);
}

std::string Nexus::lm_respond(const std::string& input,
                              const lm::SampleOptions& options) const {
    if (!lm_.ready() || input.empty()) return {};

    // Anchor the prompt on what the graph knows about the words in the input:
    // the model then continues using whatever grammar it learned.
    std::string prompt = input;
    const std::vector<std::string> words = lm::Tokenizer::split(input);

    std::ostringstream facts;
    std::size_t factCount = 0;
    for (const std::string& word : words) {
        if (word.size() < 2) continue;
        const Concept* subject = store_->find_by_canonical(canonicalize(word));
        if (!subject) continue;
        for (RelationId rid : store_->out_edges(subject->id())) {
            const Relation* r = store_->find(rid);
            if (!r) continue;
            const Concept* to = store_->find(r->to());
            if (!to) continue;
            facts << " " << subject->canonical() << " " << to_string(r->kind()) << " "
                  << to->canonical() << ".";
            ++factCount;
            if (factCount >= 4) break;
        }
        if (factCount >= 4) break;
    }

    if (factCount > 0) prompt += facts.str();
    return lm_.generate(prompt, options);
}

bool Nexus::lm_ready() const noexcept { return lm_.ready(); }

std::size_t Nexus::lm_vocab_size() const noexcept { return lm_.ready() ? lm_.vocab_size() : 0; }

std::size_t Nexus::lm_parameter_count() const noexcept {
    return lm_.ready() ? lm_.parameter_count() : 0;
}

std::uint64_t Nexus::lm_tokens_seen() const noexcept {
    return lm_.ready() ? lm_.tokens_seen() : 0;
}

double Nexus::lm_perplexity(const std::string& text) const {
    if (!lm_.ready() || text.empty()) return 0.0;
    return lm_.perplexity(text);
}

bool Nexus::lm_save(const std::string& path, std::string* error) const {
    if (!lm_.ready()) {
        if (error) *error = "el modelo de lenguaje no está entrenado";
        return false;
    }
    lm::LmStore store;
    if (!store.open(path)) {
        if (error) *error = store.error();
        return false;
    }
    if (!store.ensure_schema()) {
        if (error) *error = store.error();
        return false;
    }
    const std::int64_t id = store.save(lm_.serialize(), lm_.vocab_size(), lm_.parameter_count(),
                                       lm_.tokens_seen(), lmLastPerplexity_, "nexus");
    if (id <= 0) {
        if (error) *error = "no se pudo escribir el modelo";
        return false;
    }
    return true;
}

bool Nexus::lm_load(const std::string& path, std::string* error) {
    lm::LmStore store;
    if (!store.open(path)) {
        if (error) *error = store.error();
        return false;
    }
    const auto record = store.latest();
    if (!record) {
        if (error) *error = "no hay modelos guardados en esa base";
        return false;
    }
    auto restored = lm::LanguageModel::deserialize(record->blob);
    if (!restored) {
        if (error) *error = "el modelo guardado no se pudo deserializar";
        return false;
    }
    lm_ = std::move(*restored);
    lmLastPerplexity_ = record->perplexity;
    return lm_.ready();
}

}  // namespace nexus
