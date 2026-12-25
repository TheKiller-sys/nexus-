#include "neural/substrate.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace nexus::neural {
namespace {

/// Splits a canonical form into whitespace-separated tokens.
std::vector<std::string> split_tokens(const std::string& text) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : text) {
        if (c == ' ' || c == '\t' || c == ',' || c == '.' || c == ';' || c == ':') {
            if (!cur.empty()) {
                out.push_back(cur);
                cur.clear();
            }
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

}  // namespace

NeuralSubstrate::NeuralSubstrate(std::size_t dim) : dim_(dim == 0 ? 1024 : dim) {}

HyperVector NeuralSubstrate::kind_vector(ConceptKind kind) const {
    return HyperVector::random(dim_, HyperVector::hash_text(std::string("kind:") + to_string(kind)));
}

HyperVector NeuralSubstrate::role_vector(const std::string& role) const {
    return HyperVector::random(dim_, HyperVector::hash_text("role:" + role));
}

HyperVector NeuralSubstrate::encode_name(const std::string& canonical) const {
    // Word tokens plus character trigrams. Trigrams are what give the
    // substrate morphological generalization: "perro" and "perros" share most
    // of their trigrams, so they land close even if one was never observed.
    std::vector<HyperVector> parts;
    const auto tokens = split_tokens(canonical);
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        parts.push_back(HyperVector::random(dim_, HyperVector::hash_text("tok:" + tokens[i])));
    }
    const std::string padded = "^" + canonical + "$";
    if (padded.size() >= 3) {
        for (std::size_t i = 0; i + 3 <= padded.size(); ++i) {
            parts.push_back(HyperVector::random(dim_, HyperVector::hash_text("tri:" + padded.substr(i, 3))));
        }
    }
    if (parts.empty()) {
        parts.push_back(HyperVector::random(dim_, HyperVector::hash_text("empty:" + canonical)));
    }
    return HyperVector::bundle(parts);
}

HyperVector NeuralSubstrate::encode(const Concept& c) const {
    std::vector<HyperVector> parts;
    const std::string canonical = c.canonical().empty() ? c.name() : c.canonical();
    parts.push_back(encode_name(canonical));
    parts.push_back(kind_vector(c.kind()));
    const HyperVector feature_role = role_vector("feature");
    for (const auto& f : c.features()) {
        if (f.key.empty()) continue;
        const HyperVector fv = HyperVector::random(dim_, HyperVector::hash_text("feat:" + f.key));
        parts.push_back(HyperVector::bind(feature_role, fv));
    }
    return HyperVector::bundle(parts);
}

bool NeuralSubstrate::ensure(const Concept& c) {
    const std::uint64_t id = c.id().value();
    if (id == 0) return false;
    if (vectors_.find(id) != vectors_.end()) return false;
    vectors_.emplace(id, encode(c));
    return true;
}

bool NeuralSubstrate::has(ConceptId id) const {
    return vectors_.find(id.value()) != vectors_.end();
}

HyperVector NeuralSubstrate::vector_of(ConceptId id) const {
    auto it = vectors_.find(id.value());
    return it == vectors_.end() ? HyperVector{} : it->second;
}

void NeuralSubstrate::reinforce(std::uint64_t a, std::uint64_t b, double delta) {
    if (a == 0 || b == 0 || a == b) return;
    auto bump = [&](std::uint64_t x, std::uint64_t y) {
        double& w = weights_[x][y];
        // Saturating Hebbian update: more co-occurrences strengthen the link
        // with diminishing returns, never past 1.0.
        w = std::min(1.0, w + delta * (1.0 - w));
    };
    bump(a, b);
    bump(b, a);
}

void NeuralSubstrate::push_context(std::uint64_t id) {
    if (id == 0) return;
    context_.push_back(id);
    if (context_.size() > kContextWindow) {
        context_.erase(context_.begin(), context_.begin() + (context_.size() - kContextWindow));
    }
}

void NeuralSubstrate::observe(const std::vector<ConceptId>& concepts, double weight) {
    if (concepts.empty()) return;
    for (std::size_t i = 0; i < concepts.size(); ++i) {
        const std::uint64_t a = concepts[i].value();
        if (vectors_.find(a) == vectors_.end()) continue;
        for (std::size_t j = i + 1; j < concepts.size(); ++j) {
            const std::uint64_t b = concepts[j].value();
            if (vectors_.find(b) == vectors_.end()) continue;
            reinforce(a, b, weight);
        }
        push_context(a);
    }
}

void NeuralSubstrate::observe_relation(const Relation& relation) {
    const std::uint64_t from = relation.from().value();
    const std::uint64_t to = relation.to().value();
    if (from == 0 || to == 0) return;
    reinforce(from, to, 0.5);
    transitions_[from][to] += 1.0;
    push_context(from);
    push_context(to);
}

std::size_t NeuralSubstrate::association_count() const noexcept {
    std::size_t total = 0;
    for (const auto& [a, m] : weights_) {
        (void)a;
        total += m.size();
    }
    return total / 2;  // stored symmetrically
}

std::size_t NeuralSubstrate::transition_count() const noexcept {
    std::size_t total = 0;
    for (const auto& [a, m] : transitions_) {
        (void)a;
        total += m.size();
    }
    return total;
}

std::vector<SimilarConcept> NeuralSubstrate::nearest(const HyperVector& probe,
                                                     std::size_t k) const {
    std::vector<SimilarConcept> out;
    if (probe.empty() || k == 0) return out;
    out.reserve(vectors_.size());
    for (const auto& [id, vec] : vectors_) {
        out.push_back(SimilarConcept{ConceptId(id), probe.similarity(vec)});
    }
    if (out.size() > k) {
        std::partial_sort(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(k), out.end(),
                          [](const SimilarConcept& a, const SimilarConcept& b) {
                              return a.similarity > b.similarity;
                          });
        out.resize(k);
    } else {
        std::sort(out.begin(), out.end(), [](const SimilarConcept& a, const SimilarConcept& b) {
            return a.similarity > b.similarity;
        });
    }
    return out;
}

std::vector<SimilarConcept> NeuralSubstrate::neighbours(ConceptId seed, std::size_t k) const {
    const std::uint64_t id = seed.value();
    const HyperVector probe = vector_of(seed);
    if (probe.empty()) return {};
    std::vector<SimilarConcept> all;
    all.reserve(vectors_.size());
    for (const auto& [other, vec] : vectors_) {
        if (other == id) continue;
        all.push_back(SimilarConcept{ConceptId(other), probe.similarity(vec)});
    }
    if (all.size() > k) {
        std::partial_sort(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(k), all.end(),
                          [](const SimilarConcept& a, const SimilarConcept& b) {
                              return a.similarity > b.similarity;
                          });
        all.resize(k);
    } else {
        std::sort(all.begin(), all.end(), [](const SimilarConcept& a, const SimilarConcept& b) {
            return a.similarity > b.similarity;
        });
    }
    return all;
}

HyperVector NeuralSubstrate::prototype(const std::vector<ConceptId>& members) const {
    std::vector<HyperVector> vecs;
    vecs.reserve(members.size());
    for (ConceptId id : members) {
        const HyperVector v = vector_of(id);
        if (!v.empty()) vecs.push_back(v);
    }
    return HyperVector::bundle(vecs);
}

std::optional<SimilarConcept> NeuralSubstrate::analogy(ConceptId a, ConceptId b,
                                                       ConceptId c) const {
    const HyperVector va = vector_of(a);
    const HyperVector vb = vector_of(b);
    const HyperVector vc = vector_of(c);
    if (va.empty() || vb.empty() || vc.empty()) return std::nullopt;

    // Transformation T(x) = x ⊗ (a ⊗ b) satisfies T(a) ≈ b. Applying it to c
    // yields the vector that should sit nearest to the analogous d.
    const HyperVector relation = HyperVector::bind(va, vb);
    const HyperVector probe = HyperVector::bind(relation, vc);

    const auto ids = {a.value(), b.value(), c.value()};
    std::optional<SimilarConcept> best;
    for (const auto& [id, vec] : vectors_) {
        if (std::find(ids.begin(), ids.end(), id) != ids.end()) continue;
        const double sim = probe.similarity(vec);
        if (!best || sim > best->similarity) best = SimilarConcept{ConceptId(id), sim};
    }
    return best;
}

std::optional<SimilarConcept> NeuralSubstrate::predict_next(
    const std::vector<ConceptId>& context) const {
    if (context.empty()) return std::nullopt;

    std::unordered_map<std::uint64_t, double> scores;
    // Transition evidence from the most recent concept.
    auto tr = transitions_.find(context.back().value());
    if (tr != transitions_.end()) {
        for (const auto& [next, count] : tr->second) {
            scores[next] += 2.0 * count;
        }
    }
    // Contextual evidence: how close each concept sits to the focus bundle.
    const HyperVector cv = context_vector();
    if (!cv.empty()) {
        for (const auto& [id, vec] : vectors_) {
            const double sim = cv.similarity(vec);
            if (sim > 0.0) scores[id] += sim;
        }
    }
    if (scores.empty()) return std::nullopt;

    std::uint64_t bestId = 0;
    double bestScore = 0.0;
    for (const auto& [id, score] : scores) {
        if (score > bestScore) {
            bestScore = score;
            bestId = id;
        }
    }
    if (bestId == 0) return std::nullopt;
    const HyperVector v = vector_of(ConceptId(bestId));
    const double sim = cv.empty() ? 0.0 : cv.similarity(v);
    return SimilarConcept{ConceptId(bestId), sim};
}

HyperVector NeuralSubstrate::context_vector() const {
    if (context_.empty()) return {};
    std::vector<HyperVector> parts;
    parts.reserve(context_.size());
    for (std::size_t i = 0; i < context_.size(); ++i) {
        const HyperVector v = HyperVector::bind(
            vector_of(ConceptId(context_[i])), role_vector("ctx"));
        if (!v.empty()) parts.push_back(HyperVector::permute(v, i + 1));
    }
    return HyperVector::bundle(parts);
}

std::optional<ConceptId> NeuralSubstrate::context_winner() const {
    if (context_.empty()) return std::nullopt;
    const HyperVector cv = context_vector();
    if (cv.empty()) return std::optional<ConceptId>(ConceptId(context_.back()));
    std::uint64_t best = context_.back();
    double bestSim = -2.0;
    for (std::uint64_t id : context_) {
        const HyperVector v = vector_of(ConceptId(id));
        if (v.empty()) continue;
        const double sim = cv.similarity(v);
        if (sim > bestSim) {
            bestSim = sim;
            best = id;
        }
    }
    return ConceptId(best);
}

double NeuralSubstrate::association(ConceptId a, ConceptId b) const {
    auto it = weights_.find(a.value());
    if (it == weights_.end()) return 0.0;
    auto jt = it->second.find(b.value());
    return jt == it->second.end() ? 0.0 : jt->second;
}

std::string NeuralSubstrate::serialize() const {
    std::ostringstream out;
    out << "NEURAL_V1 " << dim_ << "\n";
    out << "V " << vectors_.size() << "\n";
    for (const auto& [id, vec] : vectors_) {
        out << "VV " << id << " " << HyperVector::to_hex(vec.pack()) << "\n";
    }
    out << "W " << weights_.size() << "\n";
    for (const auto& [a, m] : weights_) {
        for (const auto& [b, w] : m) {
            if (a < b) out << "WW " << a << " " << b << " " << w << "\n";
        }
    }
    out << "T " << transitions_.size() << "\n";
    for (const auto& [a, m] : transitions_) {
        for (const auto& [b, c] : m) {
            out << "TT " << a << " " << b << " " << c << "\n";
        }
    }
    out << "C " << context_.size() << "\n";
    for (std::uint64_t id : context_) out << "CC " << id << "\n";
    return out.str();
}

bool NeuralSubstrate::deserialize(const std::string& data) {
    std::istringstream in(data);
    std::string line;
    if (!std::getline(in, line)) return false;
    if (line.rfind("NEURAL_V1 ", 0) != 0) return false;
    try {
        dim_ = static_cast<std::size_t>(std::stoull(line.substr(10)));
    } catch (...) {
        return false;
    }
    if (dim_ == 0) dim_ = 1024;
    vectors_.clear();
    weights_.clear();
    transitions_.clear();
    context_.clear();

    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream ls(line);
        std::string tag;
        ls >> tag;
        if (tag == "VV") {
            std::uint64_t id = 0;
            std::string hex;
            if (!(ls >> id >> hex)) continue;
            HyperVector v = HyperVector::unpack(HyperVector::from_hex(hex));
            if (!v.empty()) vectors_[id] = std::move(v);
        } else if (tag == "WW") {
            std::uint64_t a = 0, b = 0;
            double w = 0.0;
            if (!(ls >> a >> b >> w)) continue;
            weights_[a][b] = w;
            weights_[b][a] = w;
        } else if (tag == "TT") {
            std::uint64_t a = 0, b = 0;
            double c = 0.0;
            if (!(ls >> a >> b >> c)) continue;
            transitions_[a][b] = c;
        } else if (tag == "CC") {
            std::uint64_t id = 0;
            if (!(ls >> id)) continue;
            context_.push_back(id);
            if (context_.size() > kContextWindow) context_.erase(context_.begin());
        }
    }
    return true;
}

void NeuralSubstrate::remap_ids(const std::unordered_map<std::uint64_t, std::uint64_t>& remap) {
    if (remap.empty()) return;

    std::unordered_map<std::uint64_t, HyperVector> vectors;
    vectors.reserve(vectors_.size());
    for (auto& [id, vec] : vectors_) {
        auto it = remap.find(id);
        if (it != remap.end()) vectors.emplace(it->second, std::move(vec));
    }
    vectors_ = std::move(vectors);

    std::unordered_map<std::uint64_t, std::unordered_map<std::uint64_t, double>> weights;
    for (auto& [a, m] : weights_) {
        auto ra = remap.find(a);
        if (ra == remap.end()) continue;
        auto& dest = weights[ra->second];
        for (auto& [b, w] : m) {
            auto rb = remap.find(b);
            if (rb == remap.end()) continue;
            dest[rb->second] = w;
        }
    }
    weights_ = std::move(weights);

    std::unordered_map<std::uint64_t, std::unordered_map<std::uint64_t, double>> transitions;
    for (auto& [a, m] : transitions_) {
        auto ra = remap.find(a);
        if (ra == remap.end()) continue;
        auto& dest = transitions[ra->second];
        for (auto& [b, c] : m) {
            auto rb = remap.find(b);
            if (rb == remap.end()) continue;
            dest[rb->second] = c;
        }
    }
    transitions_ = std::move(transitions);

    std::vector<std::uint64_t> context;
    context.reserve(context_.size());
    for (std::uint64_t id : context_) {
        auto it = remap.find(id);
        if (it != remap.end()) context.push_back(it->second);
    }
    context_ = std::move(context);
}

}  // namespace nexus::neural
