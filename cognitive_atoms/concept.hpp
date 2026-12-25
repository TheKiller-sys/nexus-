#pragma once

#include "core/types.hpp"
#include "infrastructure/ids.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace nexus {

/// Structural kind of a concept. This is not a taxonomy of the world, it is a
/// taxonomy of cognitive roles: what the concept *does* in reasoning.
enum class ConceptKind {
    Entity,     ///< a thing that exists (dog, Madrid, Maria)
    Property,   ///< an attribute (red, heavy, fast)
    Action,     ///< something that can happen (run, break, buy)
    State,      ///< a condition (broken, open, alive)
    Abstract,   ///< a relation-like notion (justice, causality)
    Quantity,   ///< measurable magnitude (3, large, twice)
    Event,      ///< a bounded occurrence
    Composite,  ///< composed from other concepts
};

[[nodiscard]] const char* to_string(ConceptKind kind) noexcept;
[[nodiscard]] std::optional<ConceptKind> concept_kind_from_string(const std::string& s);

/// A feature vector entry. Concepts carry a sparse set of weighted features
/// used for similarity, analogy and fast association. This is the
/// connectionist half of the architecture: no gradients, just distributed
/// symbolic features.
struct Feature {
    std::string key;
    double weight{1.0};

    friend bool operator==(const Feature& a, const Feature& b) noexcept {
        return a.key == b.key && a.weight == b.weight;
    }
};

/// The fundamental unit of knowledge. A concept is identified by a stable id
/// and a canonical name, carries a kind, a sparse feature vector, a confidence
/// and full provenance.
class Concept {
public:
    Concept() = default;

    static Concept create(std::string name, ConceptKind kind, Provenance provenance);

    [[nodiscard]] ConceptId id() const noexcept { return id_; }
    void set_id(ConceptId id) noexcept { id_ = id; }

    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    void set_name(std::string name) { name_ = std::move(name); }

    [[nodiscard]] const std::string& canonical() const noexcept { return canonical_; }
    void set_canonical(std::string canonical) { canonical_ = std::move(canonical); }

    /// Optional sense discriminator for polysemous words. Empty means "single
    /// sense"; "banco#financiero" and "banco#asiento" are distinct concepts
    /// that share the same canonical form.
    [[nodiscard]] const std::string& sense_id() const noexcept { return sense_id_; }
    void set_sense_id(std::string s) { sense_id_ = std::move(s); }
    [[nodiscard]] bool has_sense() const noexcept { return !sense_id_.empty(); }

    [[nodiscard]] ConceptKind kind() const noexcept { return kind_; }
    void set_kind(ConceptKind kind) noexcept { kind_ = kind; }

    [[nodiscard]] const std::string& description() const noexcept { return description_; }
    void set_description(std::string d) { description_ = std::move(d); }

    [[nodiscard]] const Confidence& confidence() const noexcept { return confidence_; }
    Confidence& confidence() noexcept { return confidence_; }

    [[nodiscard]] const Provenance& provenance() const noexcept { return provenance_; }
    void set_provenance(Provenance p) { provenance_ = std::move(p); }

    [[nodiscard]] const std::vector<Feature>& features() const noexcept { return features_; }
    void add_feature(std::string key, double weight);
    void set_features(std::vector<Feature> features);

    [[nodiscard]] const std::vector<ConceptId>& parts() const noexcept { return parts_; }
    void add_part(ConceptId id);
    [[nodiscard]] bool is_composite() const noexcept { return !parts_.empty(); }

    [[nodiscard]] std::int64_t createdAtMs() const noexcept { return createdAtMs_; }
    [[nodiscard]] std::int64_t updatedAtMs() const noexcept { return updatedAtMs_; }
    void touch() noexcept;

    /// Cosine similarity over the sparse feature vectors. Returns [0,1].
    [[nodiscard]] double similarity(const Concept& other) const;

    /// Jaccard similarity over feature keys only. Cheaper, used by the
    /// intuitive core for fast screening.
    [[nodiscard]] double key_overlap(const Concept& other) const;

    [[nodiscard]] std::string to_string() const;

private:
    ConceptId id_;
    std::string name_;
    std::string canonical_;
    std::string sense_id_;
    ConceptKind kind_{ConceptKind::Entity};
    std::string description_;
    Confidence confidence_;
    Provenance provenance_;
    std::vector<Feature> features_;
    std::vector<ConceptId> parts_;
    std::int64_t createdAtMs_{0};
    std::int64_t updatedAtMs_{0};
};

/// Normalizes a raw name into a canonical form: lowercase, trimmed, accents
/// stripped, internal whitespace collapsed. Two concepts with the same
/// canonical form are candidates for deduplication.
std::string canonicalize(const std::string& raw);

/// Strips diacritics from UTF-8 text for the subset used by the lexicon.
std::string strip_accents(const std::string& text);

}  // namespace nexus
