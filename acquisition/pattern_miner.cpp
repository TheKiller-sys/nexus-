#include "acquisition/pattern_miner.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>

namespace nexus::acquisition {

namespace {

/// Canonical shape descriptor for one observation, ignoring concrete ids.
/// Two observations with the same descriptor have the same structure.
std::string shape_of(const Observation& obs) {
    // Build a local index of concept -> position so ids become irrelevant.
    std::map<ConceptId, std::size_t> index;
    std::size_t i = 0;
    for (const auto& n : obs.nodes) index[n.id] = i++;

    std::vector<std::string> parts;
    parts.reserve(obs.nodes.size() + obs.edges.size());

    for (const auto& n : obs.nodes) {
        parts.push_back("n:" + std::string(nexus::to_string(n.kind)));
    }
    for (const auto& e : obs.edges) {
        auto f = index.find(e.from);
        auto t = index.find(e.to);
        if (f == index.end() || t == index.end()) continue;
        // Direction and relation kind matter; concrete ids do not.
        parts.push_back("e:" + e.relation_kind + ":" + std::to_string(f->second) + "->" +
                        std::to_string(t->second));
    }
    std::sort(parts.begin(), parts.end());

    std::string sig;
    for (const auto& p : parts) {
        sig += p;
        sig += '|';
    }
    return sig;
}

/// Counts how many elements of `a` are missing from `b` (multiset difference
/// size). Used to detect near-misses: distance 1 means "almost this shape".
std::size_t element_distance(const std::vector<std::string>& a,
                             const std::vector<std::string>& b) {
    std::multiset<std::string> sa(a.begin(), a.end());
    std::multiset<std::string> sb(b.begin(), b.end());
    std::size_t diff = 0;
    for (const auto& x : sa) {
        auto it = sb.find(x);
        if (it == sb.end()) {
            ++diff;
        } else {
            sb.erase(it);
        }
    }
    for (const auto& x : sb) {
        (void)x;
        ++diff;
    }
    return diff;
}

std::vector<std::string> shape_elements(const Observation& obs) {
    std::map<ConceptId, std::size_t> index;
    std::size_t i = 0;
    for (const auto& n : obs.nodes) index[n.id] = i++;

    std::vector<std::string> parts;
    for (const auto& n : obs.nodes) {
        parts.push_back("n:" + std::string(nexus::to_string(n.kind)));
    }
    for (const auto& e : obs.edges) {
        auto f = index.find(e.from);
        auto t = index.find(e.to);
        if (f == index.end() || t == index.end()) continue;
        parts.push_back("e:" + e.relation_kind + ":" + std::to_string(f->second) + "->" +
                        std::to_string(t->second));
    }
    std::sort(parts.begin(), parts.end());
    return parts;
}

}  // namespace

std::vector<StructuralPattern> PatternMiner::mine(
    const std::vector<Observation>& observations) const {
    std::vector<StructuralPattern> out;
    if (observations.empty()) return out;

    // Group observations by canonical shape. This is the structural grouping:
    // observations land in the same bucket only when their SHAPE matches, not
    // when their labels or ids happen to co-occur.
    std::map<std::string, std::vector<std::size_t>> by_shape;
    for (std::size_t i = 0; i < observations.size(); ++i) {
        by_shape[shape_of(observations[i])].push_back(i);
    }

    for (const auto& [sig, members] : by_shape) {
        if (members.size() < config_.min_support) continue;

        const Observation& proto = observations[members.front()];
        if (proto.nodes.size() > config_.max_roles) continue;

        StructuralPattern p;
        p.shape_signature = sig;
        p.total_examined = observations.size();

        // Roles: one per node in the prototype, named by position. These names
        // are provisional; schema building may rename them.
        std::map<ConceptId, std::string> role_of;
        for (std::size_t k = 0; k < proto.nodes.size(); ++k) {
            StructuralPattern::DiscoveredRole role;
            role.name = "r" + std::to_string(k);
            role.kind = proto.nodes[k].kind;
            role.occurrences = members.size();
            role_of[proto.nodes[k].id] = role.name;
            p.roles.push_back(std::move(role));
        }

        // Relations: aggregate by (from_role, to_role, kind).
        std::map<std::string, std::size_t> rel_counts;
        std::map<std::string, StructuralPattern::DiscoveredRelation> rel_info;
        for (std::size_t idx : members) {
            const Observation& o = observations[idx];
            std::map<ConceptId, std::string> local_role;
            for (std::size_t k = 0; k < o.nodes.size() && k < p.roles.size(); ++k) {
                local_role[o.nodes[k].id] = p.roles[k].name;
            }
            for (const auto& e : o.edges) {
                auto f = local_role.find(e.from);
                auto t = local_role.find(e.to);
                if (f == local_role.end() || t == local_role.end()) continue;
                std::string key = f->second + "->" + t->second + ":" + e.relation_kind;
                rel_counts[key]++;
                rel_info[key] = StructuralPattern::DiscoveredRelation{
                    f->second, t->second, e.relation_kind, 0};
            }
        }
        for (auto& [key, count] : rel_counts) {
            auto info = rel_info[key];
            info.occurrences = count;
            p.relations.push_back(std::move(info));
        }

        for (std::size_t idx : members) {
            p.supporting_observations.push_back(observations[idx].id);
        }

        // Near-misses: observations with distance exactly 1 from this shape.
        // These are the contrast cases that make the pattern testable.
        if (config_.collect_near_misses) {
            std::vector<std::string> proto_elems = shape_elements(proto);
            for (const auto& o : observations) {
                if (shape_of(o) == sig) continue;
                std::vector<std::string> other = shape_elements(o);
                if (element_distance(proto_elems, other) == 1) {
                    p.near_miss_observations.push_back(o.id);
                }
            }
        }

        out.push_back(std::move(p));
    }

    // Deterministic order: strongest support first, then by signature.
    std::sort(out.begin(), out.end(), [](const StructuralPattern& a, const StructuralPattern& b) {
        if (a.supporting_observations.size() != b.supporting_observations.size()) {
            return a.supporting_observations.size() > b.supporting_observations.size();
        }
        return a.shape_signature < b.shape_signature;
    });

    return out;
}

}  // namespace nexus::acquisition
