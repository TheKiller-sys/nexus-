#include "acquisition/acquisition_cycle.hpp"

#include "infrastructure/clock.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace nexus::acquisition {

using concept_model::ConceptObject;
using concept_model::ConceptSchema;
using concept_model::Constraint;
using concept_model::Recognizer;
using concept_model::Role;
using concept_model::RoleType;

namespace {

RoleType role_type_for(ConceptKind kind) {
    switch (kind) {
        case ConceptKind::Entity: return RoleType::Entity;
        case ConceptKind::Property: return RoleType::Property;
        case ConceptKind::Action: return RoleType::Action;
        case ConceptKind::State: return RoleType::State;
        case ConceptKind::Quantity: return RoleType::Quantity;
        case ConceptKind::Abstract: return RoleType::Relation;
        case ConceptKind::Event: return RoleType::Action;
        case ConceptKind::Composite: return RoleType::Any;
    }
    return RoleType::Any;
}

}  // namespace

std::optional<ConceptSchema> SchemaBuilder::build(const StructuralPattern& pattern,
                                                  const std::string& name) const {
    if (pattern.roles.empty()) return std::nullopt;

    ConceptSchema schema = ConceptSchema::create(name);

    for (const auto& r : pattern.roles) {
        Role role;
        role.name = r.name;
        role.type = role_type_for(r.kind);
        role.cardinality = concept_model::Cardinality::One;
        role.required = true;
        schema.add_role(std::move(role));
    }

    for (const auto& rel : pattern.relations) {
        schema.add_role_relation(rel.from_role, rel.to_role, rel.relation_kind);
    }

    // Constraints are derived ONLY from what the pattern observed. If every
    // supporting observation had distinct fillers for two roles, we record
    // that; we never invent a constraint the data did not show.
    for (std::size_t i = 0; i < pattern.roles.size(); ++i) {
        for (std::size_t j = i + 1; j < pattern.roles.size(); ++j) {
            if (pattern.roles[i].kind == pattern.roles[j].kind &&
                pattern.roles[i].occurrences == pattern.supporting_observations.size() &&
                pattern.roles[j].occurrences == pattern.supporting_observations.size()) {
                Constraint c;
                c.kind = Constraint::Kind::DistinctFillers;
                c.role_a = pattern.roles[i].name;
                c.role_b = pattern.roles[j].name;
                c.description = "roles '" + c.role_a + "' and '" + c.role_b +
                                "' were distinct in every supporting observation";
                schema.add_constraint(std::move(c));
            }
        }
    }

    return schema;
}

Recognizer SchemaBuilder::build_recognizer(const ConceptSchema& schema) const {
    return Recognizer(schema);
}

AcquisitionCycle::Result AcquisitionCycle::run(const std::vector<Observation>& observations) const {
    Result result;
    result.observations_examined = observations.size();

    PatternMiner miner(config_.mining);
    std::vector<StructuralPattern> patterns = miner.mine(observations);
    result.patterns_found = patterns.size();

    SchemaBuilder builder;
    std::size_t produced = 0;

    for (const auto& p : patterns) {
        if (produced >= config_.max_candidates) {
            result.rejected.push_back(Result::Rejected{
                p.shape_signature, "candidate budget reached"});
            continue;
        }

        if (p.roles.empty()) {
            result.rejected.push_back(Result::Rejected{p.shape_signature, "pattern has no roles"});
            continue;
        }

        if (p.structural_support() < config_.min_structural_support) {
            result.rejected.push_back(Result::Rejected{
                p.shape_signature,
                "structural support " + std::to_string(p.structural_support()) +
                    " below threshold " + std::to_string(config_.min_structural_support)});
            continue;
        }

        // A pattern with no contrast (no near-misses) is not yet a concept:
        // nothing distinguishes it from "any graph with these nodes".
        if (!p.has_contrast()) {
            result.rejected.push_back(Result::Rejected{
                p.shape_signature, "no contrast cases; pattern is untested"});
            continue;
        }

        const std::string concept_name = "candidate_" + std::to_string(produced + 1);
        auto schema = builder.build(p, concept_name);
        if (!schema) {
            result.rejected.push_back(Result::Rejected{
                p.shape_signature, "schema builder produced nothing"});
            continue;
        }

        ConceptId anchor{nexus::next_id<ConceptTag>().value()};
        ConceptObject candidate = ConceptObject::create(
            anchor, concept_name, *schema, Provenance::evolution("acquisition cycle"));

        candidate = candidate.with_recognizer(builder.build_recognizer(*schema),
                                              epistemic::RevisionCause::Creation,
                                              "provisional recognizer from pattern");

        // The boundary records what the mining actually established: the
        // pattern was searched against the examined observations, and the
        // near-misses are the known contrast. It did NOT search exhaustively.
        concept_model::Boundary boundary;
        boundary.set_domain("observations examined by acquisition cycle");
        boundary.record_search(/*exhausted=*/false, observations.size());
        for (ConceptId near : p.near_miss_observations) {
            concept_model::BoundaryItem item;
            item.kind = concept_model::BoundaryKind::UnknownRegion;
            item.description = "near-miss: shape differs by one element";
            item.instances.push_back(near);
            item.severity = 0.3;
            item.provenance = Provenance::evolution("pattern miner near-miss");
            boundary.add(std::move(item));
        }
        candidate = candidate.with_boundary(std::move(boundary),
                                            epistemic::RevisionCause::Creation,
                                            "boundary from mined contrast");

        result.candidates.push_back(std::move(candidate));
        ++produced;
    }

    return result;
}

}  // namespace nexus::acquisition
