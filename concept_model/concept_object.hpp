#pragma once

#include "concept_model/boundary.hpp"
#include "concept_model/inference.hpp"
#include "concept_model/mapping.hpp"
#include "concept_model/recognizer.hpp"
#include "concept_model/revision_policy.hpp"
#include "concept_model/schema.hpp"
#include "core/types.hpp"
#include "epistemic/epistemic_state.hpp"
#include "epistemic/knowledge_version.hpp"
#include "epistemic/revision_record.hpp"
#include "infrastructure/ids.hpp"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace nexus::concept_model {

/// Per-component epistemic state. This is what makes partial certification
/// real: a concept can have a certified recognizer and an exploratory mapping.
struct ComponentStates {
    epistemic::EpistemicState schema{epistemic::EpistemicState::Exploratory};
    epistemic::EpistemicState recognizer{epistemic::EpistemicState::Exploratory};
    epistemic::EpistemicState inference{epistemic::EpistemicState::Exploratory};
    epistemic::EpistemicState boundary{epistemic::EpistemicState::Exploratory};
    epistemic::EpistemicState mapping{epistemic::EpistemicState::Exploratory};
    epistemic::EpistemicState revision_policy{epistemic::EpistemicState::Exploratory};

    [[nodiscard]] epistemic::EpistemicState get(epistemic::ComponentKind k) const;
    void set(epistemic::ComponentKind k, epistemic::EpistemicState s);
    [[nodiscard]] bool all_certified() const;
};

/// The aggregate concept: S, R, I, B, Pi, Rev under one identity.
///
/// Components are held by shared_ptr to CONST objects. That gives:
///  - cheap copies (7 pointers)
///  - structural sharing across versions (a schema that did not change is not
///    duplicated when the recognizer is revised)
///  - immutability: a ConceptObject is a snapshot, never mutated in place
///
/// Revisions produce a new ConceptObject with a new version and a new
/// RevisionRecord. The previous object stays alive and queryable.
class ConceptObject {
public:
    ConceptObject() = default;

    /// Creates the initial version of a concept. Every component is optional
    /// except the schema: a concept without a shape is not a concept.
    [[nodiscard]] static ConceptObject create(ConceptId anchor,
                                              std::string name,
                                              ConceptSchema schema,
                                              Provenance provenance);

    // --- Identity -----------------------------------------------------------

    [[nodiscard]] ConceptId anchor() const noexcept { return anchor_; }
    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] epistemic::KnowledgeVersion version() const noexcept { return version_; }
    [[nodiscard]] const Provenance& provenance() const noexcept { return provenance_; }
    [[nodiscard]] const Confidence& confidence() const noexcept { return confidence_; }
    Confidence& confidence() noexcept { return confidence_; }

    [[nodiscard]] std::string context() const { return context_; }
    void set_context(std::string ctx) { context_ = std::move(ctx); }

    // --- Components ---------------------------------------------------------

    [[nodiscard]] const ConceptSchema& schema() const noexcept { return *schema_; }
    [[nodiscard]] const Recognizer* recognizer() const noexcept { return recognizer_.get(); }
    [[nodiscard]] const InferenceSet* inferences() const noexcept { return inferences_.get(); }
    [[nodiscard]] const Boundary* boundary() const noexcept { return boundary_.get(); }
    [[nodiscard]] const MappingSet* mappings() const noexcept { return mappings_.get(); }
    [[nodiscard]] const RevisionPolicy* revision_policy() const noexcept {
        return revision_policy_.get();
    }

    [[nodiscard]] bool has_recognizer() const noexcept { return recognizer_ != nullptr; }
    [[nodiscard]] bool has_inferences() const noexcept { return inferences_ != nullptr; }
    [[nodiscard]] bool has_boundary() const noexcept { return boundary_ != nullptr; }
    [[nodiscard]] bool has_mappings() const noexcept { return mappings_ != nullptr; }
    [[nodiscard]] bool has_revision_policy() const noexcept {
        return revision_policy_ != nullptr;
    }

    // --- Component installation (returns a NEW version) ---------------------

    /// Installs a recognizer. Returns a new ConceptObject sharing every other
    /// component with this one.
    [[nodiscard]] ConceptObject with_recognizer(Recognizer r,
                                                epistemic::RevisionCause cause,
                                                std::string reason) const;

    [[nodiscard]] ConceptObject with_inferences(InferenceSet set,
                                                epistemic::RevisionCause cause,
                                                std::string reason) const;

    [[nodiscard]] ConceptObject with_boundary(Boundary b,
                                              epistemic::RevisionCause cause,
                                              std::string reason) const;

    [[nodiscard]] ConceptObject with_mappings(MappingSet m,
                                              epistemic::RevisionCause cause,
                                              std::string reason) const;

    [[nodiscard]] ConceptObject with_revision_policy(RevisionPolicy p,
                                                     epistemic::RevisionCause cause,
                                                     std::string reason) const;

    [[nodiscard]] ConceptObject with_schema(ConceptSchema s,
                                            epistemic::RevisionCause cause,
                                            std::string reason) const;

    // --- Epistemic state ----------------------------------------------------

    [[nodiscard]] const ComponentStates& states() const noexcept { return states_; }
    void set_state(epistemic::ComponentKind k, epistemic::EpistemicState s) {
        states_.set(k, s);
    }
    [[nodiscard]] bool is_certified(epistemic::ComponentKind k) const {
        return states_.get(k) == epistemic::EpistemicState::Certified;
    }

    // --- Revision history ---------------------------------------------------

    [[nodiscard]] const epistemic::RevisionRecord& last_revision() const noexcept {
        return last_revision_;
    }

    // --- Convenience --------------------------------------------------------

    /// Recognizes an instance using this concept's recognizer. If the concept
    /// has no recognizer, returns Abstain with OutOfDomain — never Match.
    [[nodiscard]] RecognitionResult recognize(const Instance& instance) const;

    /// Runs the concept's inferences over a recognition result.
    [[nodiscard]] std::vector<Consequence> infer(const RecognitionResult& recognition,
                                                 const Instance& instance) const;

    /// Human-readable summary for audit and debugging.
    [[nodiscard]] std::string describe() const;

private:
    ConceptObject clone_with(epistemic::RevisionCause cause, std::string reason) const;

    ConceptId anchor_;
    std::string name_;
    std::string context_;
    Provenance provenance_;
    Confidence confidence_;
    epistemic::KnowledgeVersion version_;
    epistemic::RevisionRecord last_revision_;
    ComponentStates states_;

    std::shared_ptr<const ConceptSchema> schema_;
    std::shared_ptr<const Recognizer> recognizer_;
    std::shared_ptr<const InferenceSet> inferences_;
    std::shared_ptr<const Boundary> boundary_;
    std::shared_ptr<const MappingSet> mappings_;
    std::shared_ptr<const RevisionPolicy> revision_policy_;
};

}  // namespace nexus::concept_model
