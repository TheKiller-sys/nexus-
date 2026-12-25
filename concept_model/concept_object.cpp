#include "concept_model/concept_object.hpp"

#include "infrastructure/clock.hpp"

#include <sstream>

namespace nexus::concept_model {

using epistemic::ComponentKind;
using epistemic::EpistemicState;
using epistemic::RevisionCause;

EpistemicState ComponentStates::get(ComponentKind k) const {
    switch (k) {
        case ComponentKind::Schema: return schema;
        case ComponentKind::Recognizer: return recognizer;
        case ComponentKind::Inference: return inference;
        case ComponentKind::Boundary: return boundary;
        case ComponentKind::Mapping: return mapping;
        case ComponentKind::RevisionPolicy: return revision_policy;
    }
    return EpistemicState::Exploratory;
}

void ComponentStates::set(ComponentKind k, EpistemicState s) {
    switch (k) {
        case ComponentKind::Schema: schema = s; break;
        case ComponentKind::Recognizer: recognizer = s; break;
        case ComponentKind::Inference: inference = s; break;
        case ComponentKind::Boundary: boundary = s; break;
        case ComponentKind::Mapping: mapping = s; break;
        case ComponentKind::RevisionPolicy: revision_policy = s; break;
    }
}

bool ComponentStates::all_certified() const {
    return schema == EpistemicState::Certified && recognizer == EpistemicState::Certified &&
           inference == EpistemicState::Certified && boundary == EpistemicState::Certified &&
           mapping == EpistemicState::Certified && revision_policy == EpistemicState::Certified;
}

ConceptObject ConceptObject::create(ConceptId anchor,
                                    std::string name,
                                    ConceptSchema schema,
                                    Provenance provenance) {
    ConceptObject o;
    o.anchor_ = anchor;
    o.name_ = std::move(name);
    o.provenance_ = std::move(provenance);
    o.version_ = epistemic::KnowledgeVersion{epistemic::new_lineage(), 0};
    o.schema_ = std::make_shared<const ConceptSchema>(std::move(schema));

    o.last_revision_.version = o.version_;
    o.last_revision_.cause = RevisionCause::Creation;
    o.last_revision_.reason = "concept created";
    o.last_revision_.timestampMs = nexus::now_ms();
    o.last_revision_.changed_components.push_back(ComponentKind::Schema);
    return o;
}

ConceptObject ConceptObject::clone_with(RevisionCause cause, std::string reason) const {
    ConceptObject o = *this;
    o.version_ = epistemic::KnowledgeVersion{version_.lineage, version_.revision + 1};
    o.last_revision_ = epistemic::RevisionRecord{};
    o.last_revision_.version = o.version_;
    o.last_revision_.previous = version_;
    o.last_revision_.cause = cause;
    o.last_revision_.reason = std::move(reason);
    o.last_revision_.timestampMs = nexus::now_ms();
    return o;
}

ConceptObject ConceptObject::with_recognizer(Recognizer r,
                                             RevisionCause cause,
                                             std::string reason) const {
    ConceptObject o = clone_with(cause, std::move(reason));
    o.recognizer_ = std::make_shared<const Recognizer>(std::move(r));
    o.last_revision_.changed_components.push_back(ComponentKind::Recognizer);
    return o;
}

ConceptObject ConceptObject::with_inferences(InferenceSet set,
                                             RevisionCause cause,
                                             std::string reason) const {
    ConceptObject o = clone_with(cause, std::move(reason));
    o.inferences_ = std::make_shared<const InferenceSet>(std::move(set));
    o.last_revision_.changed_components.push_back(ComponentKind::Inference);
    return o;
}

ConceptObject ConceptObject::with_boundary(Boundary b,
                                           RevisionCause cause,
                                           std::string reason) const {
    ConceptObject o = clone_with(cause, std::move(reason));
    o.boundary_ = std::make_shared<const Boundary>(std::move(b));
    o.last_revision_.changed_components.push_back(ComponentKind::Boundary);
    return o;
}

ConceptObject ConceptObject::with_mappings(MappingSet m,
                                           RevisionCause cause,
                                           std::string reason) const {
    ConceptObject o = clone_with(cause, std::move(reason));
    o.mappings_ = std::make_shared<const MappingSet>(std::move(m));
    o.last_revision_.changed_components.push_back(ComponentKind::Mapping);
    return o;
}

ConceptObject ConceptObject::with_revision_policy(RevisionPolicy p,
                                                  RevisionCause cause,
                                                  std::string reason) const {
    ConceptObject o = clone_with(cause, std::move(reason));
    o.revision_policy_ = std::make_shared<const RevisionPolicy>(std::move(p));
    o.last_revision_.changed_components.push_back(ComponentKind::RevisionPolicy);
    return o;
}

ConceptObject ConceptObject::with_schema(ConceptSchema s,
                                         RevisionCause cause,
                                         std::string reason) const {
    ConceptObject o = clone_with(cause, std::move(reason));
    o.schema_ = std::make_shared<const ConceptSchema>(std::move(s));
    o.last_revision_.changed_components.push_back(ComponentKind::Schema);
    return o;
}

RecognitionResult ConceptObject::recognize(const Instance& instance) const {
    if (recognizer_ == nullptr) {
        RecognitionResult r;
        r.result = MatchResult::Abstain;
        r.reason = AbstainReason::OutOfDomain;
        r.detail = "concept has no recognizer installed";
        return r;
    }
    return recognizer_->recognize(instance);
}

std::vector<Consequence> ConceptObject::infer(const RecognitionResult& recognition,
                                              const Instance& instance) const {
    if (inferences_ == nullptr) return {};
    return inferences_->derive(recognition, instance);
}

std::string ConceptObject::describe() const {
    std::ostringstream os;
    os << "concept " << name_ << " [" << anchor_.str() << "] v" << version_.str() << "\n";
    os << "  context: " << (context_.empty() ? "(none)" : context_) << "\n";
    os << "  schema: " << schema_->role_count() << " roles, "
       << schema_->role_relations().size() << " role relations, "
       << schema_->constraints().size() << " constraints\n";
    os << "  schema state: " << epistemic::to_string(states_.schema) << "\n";
    os << "  recognizer: " << (has_recognizer() ? "present" : "absent")
       << " (" << epistemic::to_string(states_.recognizer) << ")\n";
    os << "  inferences: " << (has_inferences() ? std::to_string(inferences_->size()) : "0")
       << " (" << epistemic::to_string(states_.inference) << ")\n";
    os << "  boundary: " << (has_boundary() ? std::to_string(boundary_->size()) : "0")
       << " items (" << epistemic::to_string(states_.boundary) << ")\n";
    if (has_boundary()) {
        os << "    searched: " << (boundary_->has_been_searched() ? "yes" : "no")
           << ", counterexamples: " << boundary_->counterexample_count() << "\n";
    }
    os << "  mappings: " << (has_mappings() ? std::to_string(mappings_->size()) : "0")
       << " (" << epistemic::to_string(states_.mapping) << ")\n";
    os << "  revision policy: " << (has_revision_policy() ? "present" : "absent")
       << " (" << epistemic::to_string(states_.revision_policy) << ")\n";
    return os.str();
}

}  // namespace nexus::concept_model
