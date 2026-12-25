#include "lm/language_model.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>
#include <random>
#include <vector>

namespace nexus::lm {
namespace {

std::uint64_t read_u64(const std::string& blob, std::size_t& pos) {
    std::uint64_t v = 0;
    if (pos + sizeof(v) <= blob.size()) std::memcpy(&v, blob.data() + pos, sizeof(v));
    pos += sizeof(v);
    return v;
}

}  // namespace

LanguageModel::LanguageModel(Tokenizer tokenizer, LmConfig config, std::uint64_t seed)
    : tokenizer_(std::move(tokenizer)) {
    config.vocab = static_cast<int>(tokenizer_.size());
    model_ = NeuralLM(config, seed);
    ready_ = config.vocab >= 4;
}

TrainReport LanguageModel::train(const std::string& text, int epochs, std::size_t window,
                                 std::size_t maxSteps) {
    TrainReport report;
    if (!ready_ || text.empty() || epochs <= 0) return report;
    if (window < 2) window = 2;

    std::vector<int> ids = tokenizer_.encode(text, /*addBos=*/true, /*addEos=*/true);
    if (ids.size() < window + 1) return report;
    report.tokens = ids.size();

    // Start positions for every BPTT window, with half-window overlap.
    std::vector<std::size_t> starts;
    const std::size_t stride = std::max<std::size_t>(1, window / 2);
    for (std::size_t s = 0; s + window < ids.size(); s += stride) starts.push_back(s);

    std::mt19937_64 rng(0xC0FFEEu);
    std::vector<double> recentLosses;
    double firstLoss = 0.0;
    bool first = true;
    std::size_t steps = 0;

    for (int epoch = 0; epoch < epochs && steps < maxSteps; ++epoch) {
        std::shuffle(starts.begin(), starts.end(), rng);
        for (std::size_t s : starts) {
            if (steps >= maxSteps) break;
            std::vector<int> inputs(ids.begin() + static_cast<long>(s),
                                    ids.begin() + static_cast<long>(s + window));
            std::vector<int> targets(ids.begin() + static_cast<long>(s + 1),
                                     ids.begin() + static_cast<long>(s + 1 + window));
            const double loss = model_.train_step(inputs, targets);
            if (first) {
                firstLoss = loss;
                first = false;
            }
            recentLosses.push_back(loss);
            if (recentLosses.size() > 50) recentLosses.erase(recentLosses.begin());
            ++steps;
        }
    }

    report.steps = steps;
    report.initialLoss = firstLoss;
    if (!recentLosses.empty()) {
        const double sum = std::accumulate(recentLosses.begin(), recentLosses.end(), 0.0);
        report.finalLoss = sum / static_cast<double>(recentLosses.size());
        report.perplexity = std::exp(std::min(report.finalLoss, 50.0));
    }
    return report;
}

std::string LanguageModel::generate(const std::string& prompt,
                                    const SampleOptions& options) const {
    if (!ready_) return prompt;

    std::vector<int> ids = tokenizer_.encode(prompt, /*addBos=*/true, /*addEos=*/false);
    if (ids.empty()) ids.push_back(Tokenizer::kBOS);

    std::vector<double> hidden = model_.advance(ids);
    std::vector<int> generated = ids;
    std::vector<int> recent;

    std::mt19937_64 rng(options.seed);
    const std::size_t maxTokens = options.maxTokens == 0 ? 1 : options.maxTokens;
    const double temperature = options.temperature <= 0.0 ? 1.0 : options.temperature;

    for (std::size_t i = 0; i < maxTokens; ++i) {
        std::vector<double> probs = model_.output_probs(hidden);
        const std::size_t V = probs.size();
        if (V == 0) break;

        // Repetition penalty on the recent window: discourages loops without
        // forbidding the token outright.
        if (options.repetitionPenalty > 1.0 && !recent.empty()) {
            for (int t : recent) {
                if (t >= 0 && static_cast<std::size_t>(t) < V)
                    probs[static_cast<std::size_t>(t)] /= options.repetitionPenalty;
            }
        }

        // Temperature: logits scaled before the softmax.
        if (temperature != 1.0) {
            double sum = 0.0;
            for (double& p : probs) {
                p = std::pow(std::max(p, 1e-12), 1.0 / temperature);
                sum += p;
            }
            if (sum > 0.0)
                for (double& p : probs) p /= sum;
        }

        // Top-k.
        std::vector<std::size_t> order(V);
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(),
                  [&](std::size_t a, std::size_t b) { return probs[a] > probs[b]; });
        std::size_t limit = V;
        if (options.topK > 0 && options.topK < V) limit = options.topK;

        // Top-p (nucleus).
        if (options.topP > 0.0 && options.topP < 1.0) {
            double cumulative = 0.0;
            std::size_t nucleus = 0;
            for (std::size_t k = 0; k < limit; ++k) {
                cumulative += probs[order[k]];
                nucleus = k + 1;
                if (cumulative >= options.topP) break;
            }
            limit = std::max<std::size_t>(1, nucleus);
        }

        double total = 0.0;
        for (std::size_t k = 0; k < limit; ++k) total += probs[order[k]];
        if (total <= 0.0) break;

        std::uniform_real_distribution<double> uniform(0.0, total);
        double pick = uniform(rng);
        int chosen = order[0];
        for (std::size_t k = 0; k < limit; ++k) {
            pick -= probs[order[k]];
            if (pick <= 0.0) {
                chosen = static_cast<int>(order[k]);
                break;
            }
        }

        if (chosen == Tokenizer::kEOS) break;
        generated.push_back(chosen);
        recent.push_back(chosen);
        if (recent.size() > 12) recent.erase(recent.begin());
        hidden = model_.advance_one(chosen, hidden);
    }

    std::string text = tokenizer_.decode(generated);
    if (!text.empty() && text.back() != '.' && text.back() != '!' && text.back() != '?')
        text.push_back('.');
    return text;
}

double LanguageModel::perplexity(const std::string& text, std::size_t window) const {
    if (!ready_ || text.empty()) return 0.0;
    if (window < 2) window = 2;

    const std::vector<int> ids = tokenizer_.encode(text, true, true);
    if (ids.size() < window + 1) return 0.0;

    double totalLoss = 0.0;
    std::size_t windows = 0;
    const std::size_t stride = std::max<std::size_t>(1, window / 2);
    for (std::size_t s = 0; s + window < ids.size(); s += stride) {
        const std::vector<int> inputs(ids.begin() + static_cast<long>(s),
                                      ids.begin() + static_cast<long>(s + window));
        const std::vector<int> targets(ids.begin() + static_cast<long>(s + 1),
                                       ids.begin() + static_cast<long>(s + 1 + window));
        totalLoss += model_.sequence_loss(inputs, targets);
        ++windows;
    }
    if (windows == 0) return 0.0;
    return std::exp(std::min(totalLoss / static_cast<double>(windows), 50.0));
}

std::string LanguageModel::serialize() const {
    if (!ready_) return {};
    const std::string tokBlob = tokenizer_.serialize();
    const std::string modelBlob = model_.serialize();

    std::string out = "NXLMODEL1";
    auto put_u64 = [&](std::uint64_t v) { out.append(reinterpret_cast<const char*>(&v), sizeof(v)); };
    put_u64(tokBlob.size());
    out += tokBlob;
    put_u64(modelBlob.size());
    out += modelBlob;
    return out;
}

std::optional<LanguageModel> LanguageModel::deserialize(const std::string& blob) {
    static constexpr char kMagic[] = "NXLMODEL1";
    constexpr std::size_t kMagicLen = 9;
    if (blob.size() < kMagicLen + 16) return std::nullopt;
    if (std::memcmp(blob.data(), kMagic, kMagicLen) != 0) return std::nullopt;

    std::size_t pos = kMagicLen;
    const std::uint64_t tokLen = read_u64(blob, pos);
    if (pos + tokLen > blob.size()) return std::nullopt;
    Tokenizer tokenizer = Tokenizer::deserialize(blob.substr(pos, tokLen));
    pos += tokLen;

    const std::uint64_t modelLen = read_u64(blob, pos);
    if (pos + modelLen > blob.size()) return std::nullopt;
    const std::string modelBlob = blob.substr(pos, modelLen);

    NeuralLM model(LmConfig{}, 1);
    if (!NeuralLM::deserialize(modelBlob, model)) return std::nullopt;

    LanguageModel lm;
    lm.tokenizer_ = std::move(tokenizer);
    lm.model_ = std::move(model);
    lm.ready_ = lm.tokenizer_.size() == static_cast<std::size_t>(lm.model_.config().vocab);
    return lm;
}

}  // namespace nexus::lm
