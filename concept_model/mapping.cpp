#include "concept_model/mapping.hpp"

#include <algorithm>
#include <sstream>

namespace nexus::concept_model {

const char* to_string(Preservation p) noexcept {
    switch (p) {
        case Preservation::Structure: return "structure";
        case Preservation::Derivability: return "derivability";
        case Preservation::SemanticProperties: return "semantic_properties";
    }
    return "structure";
}

ConceptMapping ConceptMapping::create(std::string name) {
    ConceptMapping m;
    m.name_ = std::move(name);
    return m;
}

void ConceptMapping::add_role_correspondence(std::string source_role, std::string target_role) {
    correspondences_.push_back(RoleCorrespondence{std::move(source_role), std::move(target_role)});
}

void ConceptMapping::declare_preservation(Preservation p) {
    if (!preserves(p)) declared_.push_back(p);
}

bool ConceptMapping::preserves(Preservation p) const {
    return std::find(declared_.begin(), declared_.end(), p) != declared_.end();
}

void ConceptMapping::mark_verified(Provenance evidence) {
    verified_ = true;
    refuted_ = false;
    verification_provenance_ = std::move(evidence);
}

void ConceptMapping::mark_refuted(std::string reason) {
    refuted_ = true;
    verified_ = false;
    refutation_reason_ = std::move(reason);
}

std::optional<std::string> ConceptMapping::map_role(const std::string& source_role) const {
    for (const auto& c : correspondences_) {
        if (c.source_role == source_role) return c.target_role;
    }
    return std::nullopt;
}

std::string ConceptMapping::to_string() const {
    std::ostringstream os;
    os << "mapping\n";
    os << "name=" << name_ << "\n";
    os << "src=" << source_context_ << "\n";
    os << "dst=" << target_context_ << "\n";
    os << "verified=" << (verified_ ? 1 : 0) << "\n";
    os << "refuted=" << (refuted_ ? 1 : 0) << "\n";
    os << "refute_reason=" << refutation_reason_ << "\n";
    for (const auto& c : correspondences_) {
        os << "corr=" << c.source_role << ';' << c.target_role << "\n";
    }
    for (auto p : declared_) os << "preserves=" << nexus::concept_model::to_string(p) << "\n";
    return os.str();
}

std::optional<ConceptMapping> ConceptMapping::from_string(const std::string& s) {
    std::istringstream is(s);
    std::string line;
    if (!std::getline(is, line) || line != "mapping") return std::nullopt;

    ConceptMapping m;
    while (std::getline(is, line)) {
        if (line.rfind("name=", 0) == 0) {
            m.name_ = line.substr(5);
        } else if (line.rfind("src=", 0) == 0) {
            m.source_context_ = line.substr(4);
        } else if (line.rfind("dst=", 0) == 0) {
            m.target_context_ = line.substr(4);
        } else if (line.rfind("verified=", 0) == 0) {
            m.verified_ = line.substr(9) == "1";
        } else if (line.rfind("refuted=", 0) == 0) {
            m.refuted_ = line.substr(8) == "1";
        } else if (line.rfind("refute_reason=", 0) == 0) {
            m.refutation_reason_ = line.substr(14);
        } else if (line.rfind("corr=", 0) == 0) {
            std::string body = line.substr(5);
            std::size_t a = body.find(';');
            if (a == std::string::npos) return std::nullopt;
            m.correspondences_.push_back(RoleCorrespondence{body.substr(0, a), body.substr(a + 1)});
        } else if (line.rfind("preserves=", 0) == 0) {
            std::string k = line.substr(10);
            if (k == "structure") m.declared_.push_back(Preservation::Structure);
            else if (k == "derivability") m.declared_.push_back(Preservation::Derivability);
            else if (k == "semantic_properties")
                m.declared_.push_back(Preservation::SemanticProperties);
        }
    }
    if (m.name_.empty()) return std::nullopt;
    return m;
}

void MappingSet::add(ConceptMapping m) {
    mappings_.push_back(std::move(m));
}

const ConceptMapping* MappingSet::find_verified(const std::string& target_context,
                                                Preservation required) const {
    for (const auto& m : mappings_) {
        if (m.target_context() != target_context) continue;
        if (!m.verified()) continue;
        if (m.refuted()) continue;
        if (!m.preserves(required)) continue;
        return &m;
    }
    return nullptr;
}

std::string MappingSet::to_string() const {
    std::ostringstream os;
    os << "mapping_set\n";
    os << "count=" << mappings_.size() << "\n";
    for (const auto& m : mappings_) os << m.to_string();
    return os.str();
}

std::optional<MappingSet> MappingSet::from_string(const std::string& s) {
    std::istringstream is(s);
    std::string line;
    if (!std::getline(is, line) || line != "mapping_set") return std::nullopt;
    if (!std::getline(is, line) || line.rfind("count=", 0) != 0) return std::nullopt;

    MappingSet set;
    std::string current;
    bool in_mapping = false;
    while (std::getline(is, line)) {
        if (line == "mapping") {
            if (in_mapping) {
                auto m = ConceptMapping::from_string(current);
                if (!m) return std::nullopt;
                set.mappings_.push_back(std::move(*m));
                current.clear();
            }
            in_mapping = true;
            current = "mapping\n";
        } else if (in_mapping) {
            current += line;
            current += '\n';
        }
    }
    if (in_mapping) {
        auto m = ConceptMapping::from_string(current);
        if (!m) return std::nullopt;
        set.mappings_.push_back(std::move(*m));
    }
    return set;
}

}  // namespace nexus::concept_model
