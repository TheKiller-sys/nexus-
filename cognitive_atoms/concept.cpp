#include "cognitive_atoms/concept.hpp"

#include "infrastructure/clock.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>

namespace nexus {

const char* to_string(ConceptKind kind) noexcept {
    switch (kind) {
        case ConceptKind::Entity: return "entity";
        case ConceptKind::Property: return "property";
        case ConceptKind::Action: return "action";
        case ConceptKind::State: return "state";
        case ConceptKind::Abstract: return "abstract";
        case ConceptKind::Quantity: return "quantity";
        case ConceptKind::Event: return "event";
        case ConceptKind::Composite: return "composite";
    }
    return "unknown";
}

std::optional<ConceptKind> concept_kind_from_string(const std::string& s) {
    static const std::unordered_map<std::string, ConceptKind> table = {
        {"entity", ConceptKind::Entity},
        {"property", ConceptKind::Property},
        {"action", ConceptKind::Action},
        {"state", ConceptKind::State},
        {"abstract", ConceptKind::Abstract},
        {"quantity", ConceptKind::Quantity},
        {"event", ConceptKind::Event},
        {"composite", ConceptKind::Composite},
    };
    auto it = table.find(s);
    if (it == table.end()) return std::nullopt;
    return it->second;
}

Concept Concept::create(std::string name, ConceptKind kind, Provenance provenance) {
    Concept c;
    c.id_ = next_id<ConceptTag>();
    c.canonical_ = canonicalize(name);
    c.name_ = std::move(name);
    c.kind_ = kind;
    c.provenance_ = std::move(provenance);
    c.createdAtMs_ = now_ms();
    c.updatedAtMs_ = c.createdAtMs_;
    c.confidence_.value = 0.5;
    c.confidence_.mass = 0.0;
    return c;
}

void Concept::add_feature(std::string key, double weight) {
    for (auto& f : features_) {
        if (f.key == key) {
            // Running average keeps repeated observations from exploding the norm.
            f.weight = (f.weight + weight) * 0.5;
            touch();
            return;
        }
    }
    features_.push_back(Feature{std::move(key), weight});
    touch();
}

void Concept::set_features(std::vector<Feature> features) {
    features_ = std::move(features);
    touch();
}

void Concept::add_part(ConceptId id) {
    if (!id.valid()) return;
    if (std::find(parts_.begin(), parts_.end(), id) != parts_.end()) return;
    parts_.push_back(id);
    touch();
}

void Concept::touch() noexcept {
    updatedAtMs_ = now_ms();
}

double Concept::similarity(const Concept& other) const {
    if (features_.empty() || other.features_.empty()) {
        return canonical_ == other.canonical_ && !canonical_.empty() ? 1.0 : 0.0;
    }
    std::unordered_map<std::string, double> a;
    a.reserve(features_.size());
    for (const auto& f : features_) a[f.key] = f.weight;

    double dot = 0.0;
    double normB = 0.0;
    for (const auto& f : other.features_) {
        normB += f.weight * f.weight;
        auto it = a.find(f.key);
        if (it != a.end()) dot += it->second * f.weight;
    }
    double normA = 0.0;
    for (const auto& f : features_) normA += f.weight * f.weight;
    if (normA <= 0.0 || normB <= 0.0) return 0.0;
    const double cos = dot / (std::sqrt(normA) * std::sqrt(normB));
    return std::clamp(cos, 0.0, 1.0);
}

double Concept::key_overlap(const Concept& other) const {
    if (features_.empty() || other.features_.empty()) return 0.0;
    std::unordered_set<std::string> a;
    a.reserve(features_.size());
    for (const auto& f : features_) a.insert(f.key);
    std::size_t inter = 0;
    for (const auto& f : other.features_) {
        if (a.count(f.key)) ++inter;
    }
    const std::size_t uni = a.size() + other.features_.size() - inter;
    if (uni == 0) return 0.0;
    return static_cast<double>(inter) / static_cast<double>(uni);
}

std::string Concept::to_string() const {
    std::string out = "Concept(";
    out += id_.str();
    out += ", ";
    out += name_;
    out += ", ";
    out += nexus::to_string(kind_);
    out += ", conf=";
    out += std::to_string(static_cast<int>(confidence_.value * 100));
    out += "%)";
    return out;
}

std::string strip_accents(const std::string& text) {
    // UTF-8 aware mapping for Latin-1 supplement characters used in Spanish.
    static const std::unordered_map<std::string, char> table = {
        {"á", 'a'}, {"é", 'e'}, {"í", 'i'}, {"ó", 'o'}, {"ú", 'u'},
        {"Á", 'A'}, {"É", 'E'}, {"Í", 'I'}, {"Ó", 'O'}, {"Ú", 'U'},
        {"ñ", 'n'}, {"Ñ", 'N'}, {"ü", 'u'}, {"Ü", 'U'},
    };
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c < 0x80) {
            out.push_back(static_cast<char>(c));
            ++i;
            continue;
        }
        // Try 2-byte sequence.
        if ((c & 0xE0) == 0xC0 && i + 1 < text.size()) {
            std::string seq = text.substr(i, 2);
            auto it = table.find(seq);
            if (it != table.end()) {
                out.push_back(it->second);
            } else {
                out += seq;
            }
            i += 2;
            continue;
        }
        out.push_back(static_cast<char>(c));
        ++i;
    }
    return out;
}

std::string canonicalize(const std::string& raw) {
    std::string s = strip_accents(raw);
    std::string out;
    out.reserve(s.size());
    bool prev_space = true;
    for (char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (std::isspace(c)) {
            if (!prev_space) out.push_back(' ');
            prev_space = true;
            continue;
        }
        prev_space = false;
        if (std::isalnum(c) || c == '_' || c == '-' || c == '\'') {
            out.push_back(static_cast<char>(std::tolower(c)));
        }
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

}  // namespace nexus
