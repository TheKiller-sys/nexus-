#include "test_harness.hpp"

#include "concept_model/boundary.hpp"
#include "concept_model/concept_object.hpp"
#include "concept_model/concept_registry.hpp"
#include "concept_model/inference.hpp"
#include "concept_model/mapping.hpp"
#include "concept_model/recognizer.hpp"
#include "concept_model/revision_policy.hpp"
#include "concept_model/schema.hpp"
#include "core/types.hpp"
#include "epistemic/knowledge_version.hpp"

#include <string>

using namespace nexus;
using namespace nexus::concept_model;

namespace {

ConceptId cid(std::uint64_t v) { return ConceptId{v}; }

// A minimal schema: "X is a Y" — an entity filling a subject role and an
// entity filling a class role, connected by an is_a relation.
ConceptSchema make_is_a_schema() {
    ConceptSchema s = ConceptSchema::create("is_a_shape");
    s.add_role(Role{"subject", RoleType::Entity, Cardinality::One, true});
    s.add_role(Role{"class", RoleType::Entity, Cardinality::One, true});
    s.add_role_relation("subject", "class", "is_a");
    s.add_constraint(Constraint{Constraint::Kind::DistinctFillers, "subject", "class", "", "",
                                "subject and class must differ"});
    return s;
}

Instance make_is_a_instance(ConceptId subject, ConceptId klass) {
    Instance inst;
    inst.role_fillers["subject"] = {subject};
    inst.role_fillers["class"] = {klass};
    inst.edges.push_back(Instance::Edge{subject, klass, "is_a"});
    inst.kinds[subject] = ConceptKind::Entity;
    inst.kinds[klass] = ConceptKind::Entity;
    return inst;
}

}  // namespace

// ===========================================================================
// Schema (S)
// ===========================================================================

NEXUS_TEST(schema_roles_are_addressable_and_unique) {
    ConceptSchema s = make_is_a_schema();
    CHECK_EQ(s.role_count(), 2u);
    CHECK(s.find_role("subject") != nullptr);
    CHECK(s.find_role("class") != nullptr);
    CHECK(s.find_role("nonexistent") == nullptr);

    // Duplicate role is rejected.
    CHECK(!s.add_role(Role{"subject", RoleType::Any, Cardinality::One, true}));
    CHECK_EQ(s.role_count(), 2u);
}

NEXUS_TEST(schema_structural_signature_is_order_independent) {
    ConceptSchema a = ConceptSchema::create("a");
    a.add_role(Role{"x", RoleType::Entity, Cardinality::One, true});
    a.add_role(Role{"y", RoleType::Entity, Cardinality::One, true});
    a.add_role_relation("x", "y", "rel");

    ConceptSchema b = ConceptSchema::create("b");
    b.add_role(Role{"y", RoleType::Entity, Cardinality::One, true});
    b.add_role(Role{"x", RoleType::Entity, Cardinality::One, true});
    b.add_role_relation("x", "y", "rel");

    CHECK_EQ(a.structural_signature(), b.structural_signature());
    CHECK(a.name() != b.name());
}

NEXUS_TEST(schema_structural_signature_distinguishes_different_shapes) {
    ConceptSchema a = make_is_a_schema();

    ConceptSchema b = ConceptSchema::create("other");
    b.add_role(Role{"subject", RoleType::Entity, Cardinality::One, true});
    b.add_role(Role{"class", RoleType::Entity, Cardinality::One, true});
    b.add_role_relation("subject", "class", "part_of");  // different relation

    CHECK(a.structural_signature() != b.structural_signature());
}

NEXUS_TEST(schema_round_trips_through_string) {
    ConceptSchema original = make_is_a_schema();
    original.set_description("X is a Y");

    std::string text = original.to_string();
    auto parsed = ConceptSchema::from_string(text);
    CHECK(parsed.has_value());
    CHECK_EQ(parsed->name(), original.name());
    CHECK_EQ(parsed->role_count(), original.role_count());
    CHECK_EQ(parsed->role_relations().size(), original.role_relations().size());
    CHECK_EQ(parsed->constraints().size(), original.constraints().size());
    CHECK_EQ(parsed->structural_signature(), original.structural_signature());
}

NEXUS_TEST(schema_removing_role_drops_dependent_relations) {
    ConceptSchema s = make_is_a_schema();
    CHECK_EQ(s.role_relations().size(), 1u);
    CHECK(s.remove_role("class"));
    CHECK_EQ(s.role_count(), 1u);
    CHECK_EQ(s.role_relations().size(), 0u);
}

// ===========================================================================
// Recognizer (R) — the three-valued contract
// ===========================================================================

NEXUS_TEST(recognizer_matches_complete_valid_instance) {
    Recognizer r(make_is_a_schema());
    Instance inst = make_is_a_instance(cid(1), cid(2));
    RecognitionResult res = r.recognize(inst);

    CHECK(res.matched());
    CHECK_EQ(res.bindings.size(), 2u);
    CHECK_EQ(res.bindings.at("subject").value(), 1ull);
    CHECK_EQ(res.bindings.at("class").value(), 2ull);
}

NEXUS_TEST(recognizer_rejects_missing_structural_relation) {
    Recognizer r(make_is_a_schema());
    Instance inst = make_is_a_instance(cid(1), cid(2));
    inst.edges.clear();  // remove the is_a edge

    RecognitionResult res = r.recognize(inst);
    CHECK(res.rejected());
    CHECK(!res.failed_constraints.empty());
}

NEXUS_TEST(recognizer_rejects_violated_distinct_fillers) {
    Recognizer r(make_is_a_schema());
    Instance inst = make_is_a_instance(cid(5), cid(5));  // subject == class

    RecognitionResult res = r.recognize(inst);
    CHECK(res.rejected());
}

NEXUS_TEST(recognizer_abstains_when_required_role_has_no_filler) {
    Recognizer r(make_is_a_schema());
    Instance inst;
    inst.role_fillers["subject"] = {cid(1)};
    inst.kinds[cid(1)] = ConceptKind::Entity;  // subject is resolvable
    // no filler for "class" -> required role unbound

    RecognitionResult res = r.recognize(inst);
    CHECK(res.abstained());
    CHECK(res.reason == AbstainReason::NoEvidence);
    CHECK(!res.rejected());
}

NEXUS_TEST(recognizer_abstains_when_filler_kind_is_unknown) {
    Recognizer r(make_is_a_schema());
    Instance inst = make_is_a_instance(cid(1), cid(2));
    inst.kinds.clear();  // kind unknown for both fillers

    RecognitionResult res = r.recognize(inst);
    CHECK(res.abstained());
    CHECK(res.reason == AbstainReason::Undecidable);
}

NEXUS_TEST(recognizer_rejects_wrong_filler_kind) {
    ConceptSchema s = ConceptSchema::create("typed");
    s.add_role(Role{"actor", RoleType::Action, Cardinality::One, true});

    Recognizer r(s);
    Instance inst;
    inst.role_fillers["actor"] = {cid(7)};
    inst.kinds[cid(7)] = ConceptKind::Entity;  // entity, not action

    RecognitionResult res = r.recognize(inst);
    CHECK(res.rejected());
}

NEXUS_TEST(recognizer_abstains_on_budget_exhaustion) {
    Recognizer r(make_is_a_schema());
    r.set_budget(1);  // too small to bind both roles

    Instance inst = make_is_a_instance(cid(1), cid(2));
    RecognitionResult res = r.recognize(inst);
    CHECK(res.abstained());
    CHECK(res.reason == AbstainReason::NoResources);
}

NEXUS_TEST(recognizer_abstains_when_custom_predicate_unevaluated) {
    ConceptSchema s = make_is_a_schema();
    s.add_constraint(Constraint{Constraint::Kind::Custom, "", "", "", "is_alive",
                                "must be alive"});

    Recognizer r(s);
    Instance inst = make_is_a_instance(cid(1), cid(2));
    // predicate not asserted

    RecognitionResult res = r.recognize(inst);
    CHECK(res.abstained());
    CHECK(res.reason == AbstainReason::Undecidable);
}

NEXUS_TEST(recognizer_matches_when_custom_predicate_satisfied) {
    ConceptSchema s = make_is_a_schema();
    s.add_constraint(Constraint{Constraint::Kind::Custom, "", "", "", "is_alive",
                                "must be alive"});

    Recognizer r(s);
    Instance inst = make_is_a_instance(cid(1), cid(2));
    inst.satisfied_predicates.push_back("is_alive");

    RecognitionResult res = r.recognize(inst);
    CHECK(res.matched());
}

NEXUS_TEST(recognizer_round_trips_through_string) {
    Recognizer original(make_is_a_schema());
    original.set_budget(123);

    std::string text = original.to_string();
    auto parsed = Recognizer::from_string(text);
    CHECK(parsed.has_value());
    CHECK_EQ(parsed->budget(), 123u);
    CHECK_EQ(parsed->schema().structural_signature(),
             original.schema().structural_signature());
}

// ===========================================================================
// Inference (I) — derived vs hypothesis vs unknown
// ===========================================================================

NEXUS_TEST(inference_derives_when_preconditions_met) {
    InferenceRule rule = InferenceRule::create("transitive_is_a");
    rule.require_bound_role("subject");
    rule.require_bound_role("class");
    rule.require_relation("subject", "class", "is_a");
    rule.set_consequence("subject_is_a_class", "by schema structure");
    rule.set_consequence_subjects({"subject", "class"});

    Recognizer r(make_is_a_schema());
    Instance inst = make_is_a_instance(cid(1), cid(2));
    RecognitionResult rec = r.recognize(inst);

    Consequence c = rule.apply(rec, inst);
    CHECK(c.outcome == InferenceOutcome::Derived);
    CHECK_EQ(c.about.size(), 2u);
    CHECK_EQ(c.predicate, std::string("subject_is_a_class"));
}

NEXUS_TEST(inference_does_not_fire_when_schema_did_not_match) {
    InferenceRule rule = InferenceRule::create("no_fire");
    rule.require_bound_role("subject");
    rule.set_consequence("x", "y");

    Recognizer r(make_is_a_schema());
    Instance inst;
    inst.role_fillers["subject"] = {cid(1)};  // missing class -> abstain
    RecognitionResult rec = r.recognize(inst);

    Consequence c = rule.apply(rec, inst);
    CHECK(c.outcome == InferenceOutcome::Inapplicable);
}

NEXUS_TEST(inference_reports_unknown_when_predicate_not_asserted) {
    InferenceRule rule = InferenceRule::create("needs_pred");
    rule.require_bound_role("subject");
    rule.require_predicate("is_verified");
    rule.set_consequence("trusted", "requires verification");

    Recognizer r(make_is_a_schema());
    Instance inst = make_is_a_instance(cid(1), cid(2));
    RecognitionResult rec = r.recognize(inst);

    Consequence c = rule.apply(rec, inst);
    CHECK(c.outcome == InferenceOutcome::Unknown);
}

NEXUS_TEST(inference_set_skips_inapplicable_rules) {
    InferenceSet set;

    InferenceRule fires = InferenceRule::create("fires");
    fires.require_bound_role("subject");
    fires.set_consequence("a", "b");
    set.add(fires);

    InferenceRule blocked = InferenceRule::create("blocked");
    blocked.require_bound_role("missing_role");
    blocked.set_consequence("c", "d");
    set.add(blocked);

    Recognizer r(make_is_a_schema());
    Instance inst = make_is_a_instance(cid(1), cid(2));
    RecognitionResult rec = r.recognize(inst);

    auto results = set.derive(rec, inst);
    CHECK_EQ(results.size(), 1u);
    CHECK_EQ(results[0].predicate, std::string("a"));
}

NEXUS_TEST(inference_set_round_trips_through_string) {
    InferenceSet set;
    InferenceRule rule = InferenceRule::create("r1");
    rule.require_bound_role("subject");
    rule.require_relation("subject", "class", "is_a");
    rule.set_consequence("p", "j");
    rule.set_consequence_subjects({"subject"});
    set.add(rule);

    auto parsed = InferenceSet::from_string(set.to_string());
    CHECK(parsed.has_value());
    CHECK_EQ(parsed->size(), 1u);
    CHECK_EQ(parsed->rules()[0].name(), std::string("r1"));
    CHECK_EQ(parsed->rules()[0].consequence_predicate(), std::string("p"));
}

// ===========================================================================
// Boundary (B) — absence of counterexamples is not proof
// ===========================================================================

NEXUS_TEST(boundary_empty_is_not_proof_of_validity) {
    Boundary b;
    CHECK(b.empty());
    CHECK(!b.refuted());
    // The critical assertion: an unsearched boundary is NOT "clean".
    CHECK(!b.searched_and_clean());
    CHECK(!b.has_been_searched());
}

NEXUS_TEST(boundary_searched_but_not_exhausted_is_not_clean) {
    Boundary b;
    b.record_search(/*exhausted=*/false, 100);
    CHECK(b.has_been_searched());
    CHECK(!b.search_exhausted());
    CHECK(!b.searched_and_clean());
}

NEXUS_TEST(boundary_searched_exhausted_and_empty_is_clean) {
    Boundary b;
    b.record_search(/*exhausted=*/true, 100);
    CHECK(b.searched_and_clean());
    CHECK(!b.refuted());
}

NEXUS_TEST(boundary_counterexample_refutes_and_blocks_clean) {
    Boundary b;
    b.record_search(/*exhausted=*/true, 100);

    BoundaryItem item;
    item.kind = BoundaryKind::Counterexample;
    item.description = "swan_black";
    item.instances.push_back(cid(42));
    item.severity = 0.9;
    b.add(item);

    CHECK(b.refuted());
    CHECK_EQ(b.counterexample_count(), 1u);
    // Even after an exhaustive search, a counterexample means NOT clean.
    CHECK(!b.searched_and_clean());
}

NEXUS_TEST(boundary_items_are_filterable_by_kind) {
    Boundary b;
    BoundaryItem e;
    e.kind = BoundaryKind::Exception;
    e.description = "exception";
    b.add(e);

    BoundaryItem c;
    c.kind = BoundaryKind::Counterexample;
    c.description = "counterexample";
    b.add(c);

    CHECK_EQ(b.of_kind(BoundaryKind::Exception).size(), 1u);
    CHECK_EQ(b.of_kind(BoundaryKind::Counterexample).size(), 1u);
    CHECK_EQ(b.of_kind(BoundaryKind::LimitCondition).size(), 0u);
}

NEXUS_TEST(boundary_round_trips_through_string) {
    Boundary b;
    b.set_domain("mammals only");
    b.record_search(true, 50);
    BoundaryItem item;
    item.kind = BoundaryKind::Exception;
    item.description = "platypus";
    item.instances.push_back(cid(9));
    item.severity = 0.4;
    b.add(item);

    auto parsed = Boundary::from_string(b.to_string());
    CHECK(parsed.has_value());
    CHECK_EQ(parsed->domain(), std::string("mammals only"));
    CHECK(parsed->has_been_searched());
    CHECK(parsed->search_exhausted());
    CHECK_EQ(parsed->size(), 1u);
    CHECK_EQ(parsed->items()[0].instances.size(), 1u);
}

// ===========================================================================
// Mapping (Pi) — declared preservation, verified or not
// ===========================================================================

NEXUS_TEST(mapping_unverified_cannot_be_found_as_verified) {
    MappingSet set;
    ConceptMapping m = ConceptMapping::create("m1");
    m.set_contexts("biology", "engineering");
    m.add_role_correspondence("organism", "system");
    m.declare_preservation(Preservation::Structure);
    set.add(m);

    // Not verified yet.
    CHECK(set.find_verified("engineering", Preservation::Structure) == nullptr);
}

NEXUS_TEST(mapping_verified_with_required_preservation_is_found) {
    MappingSet set;
    ConceptMapping m = ConceptMapping::create("m1");
    m.set_contexts("biology", "engineering");
    m.add_role_correspondence("organism", "system");
    m.declare_preservation(Preservation::Structure);
    m.declare_preservation(Preservation::Derivability);
    m.mark_verified(Provenance::inference("checked by hand"));
    set.add(m);

    CHECK(set.find_verified("engineering", Preservation::Structure) != nullptr);
    CHECK(set.find_verified("engineering", Preservation::Derivability) != nullptr);
    // Not declared -> not found.
    CHECK(set.find_verified("engineering", Preservation::SemanticProperties) == nullptr);
}

NEXUS_TEST(mapping_refuted_is_not_used_for_transfer) {
    MappingSet set;
    ConceptMapping m = ConceptMapping::create("m1");
    m.set_contexts("a", "b");
    m.declare_preservation(Preservation::Derivability);
    m.mark_verified(Provenance::inference("ok"));
    m.mark_refuted("counterexample found");
    set.add(m);

    CHECK(m.refuted());
    CHECK(!m.verified());
    CHECK(set.find_verified("b", Preservation::Derivability) == nullptr);
}

NEXUS_TEST(mapping_role_lookup_does_not_assume_identity) {
    ConceptMapping m = ConceptMapping::create("m");
    m.add_role_correspondence("organism", "system");

    auto mapped = m.map_role("organism");
    CHECK(mapped.has_value());
    CHECK_EQ(*mapped, std::string("system"));

    // Unmapped role returns nothing, not the same name.
    CHECK(!m.map_role("unknown_role").has_value());
}

NEXUS_TEST(mapping_set_round_trips_through_string) {
    MappingSet set;
    ConceptMapping m = ConceptMapping::create("m1");
    m.set_contexts("a", "b");
    m.add_role_correspondence("x", "y");
    m.declare_preservation(Preservation::Structure);
    m.mark_verified(Provenance::inference("ok"));
    set.add(m);

    auto parsed = MappingSet::from_string(set.to_string());
    CHECK(parsed.has_value());
    CHECK_EQ(parsed->size(), 1u);
    CHECK(parsed->mappings()[0].verified());
    CHECK(parsed->mappings()[0].preserves(Preservation::Structure));
}

// ===========================================================================
// Revision policy (Rev)
// ===========================================================================

NEXUS_TEST(revision_policy_defaults_are_conservative) {
    RevisionPolicy p;
    // A false positive tightens the recognizer, not the schema.
    CHECK(p.target_for(RevisionTrigger::RecognitionFailure) == RevisionTarget::Recognizer);
    // A false negative records a boundary, not a schema change.
    CHECK(p.target_for(RevisionTrigger::RecognitionMiss) == RevisionTarget::Boundary);
    // External assertion alone changes nothing.
    CHECK(p.target_for(RevisionTrigger::ExternalAssertion) == RevisionTarget::None);
}

NEXUS_TEST(revision_policy_escalates_high_severity_boundary_to_schema) {
    RevisionPolicy p;
    p.set_schema_revision_threshold(0.8);

    RevisionDecision low = p.decide(RevisionTrigger::BoundaryViolation, 0.3);
    CHECK(low.target == RevisionTarget::Boundary);

    RevisionDecision high = p.decide(RevisionTrigger::BoundaryViolation, 0.95);
    CHECK(high.target == RevisionTarget::Schema);
}

NEXUS_TEST(revision_policy_override_is_honoured) {
    RevisionPolicy p;
    p.set_target(RevisionTrigger::RecognitionFailure, RevisionTarget::Schema);
    CHECK(p.target_for(RevisionTrigger::RecognitionFailure) == RevisionTarget::Schema);
}

NEXUS_TEST(revision_policy_round_trips_through_string) {
    RevisionPolicy p;
    p.set_schema_revision_threshold(0.55);
    p.set_target(RevisionTrigger::RecognitionMiss, RevisionTarget::Recognizer);

    auto parsed = RevisionPolicy::from_string(p.to_string());
    CHECK(parsed.has_value());
    CHECK_NEAR(parsed->schema_revision_threshold(), 0.55, 1e-9);
    CHECK(parsed->target_for(RevisionTrigger::RecognitionMiss) == RevisionTarget::Recognizer);
}

// ===========================================================================
// ConceptObject — the aggregate
// ===========================================================================

NEXUS_TEST(concept_object_creation_has_schema_and_version_zero) {
    ConceptObject c = ConceptObject::create(
        cid(100), "animal", make_is_a_schema(), Provenance::user("test"));

    CHECK_EQ(c.anchor().value(), 100ull);
    CHECK_EQ(c.name(), std::string("animal"));
    CHECK_EQ(c.version().revision, 0u);
    CHECK(!c.has_recognizer());
    CHECK(!c.has_inferences());
    CHECK(!c.has_boundary());
    CHECK(!c.has_mappings());
    CHECK(c.last_revision().cause == epistemic::RevisionCause::Creation);
}

NEXUS_TEST(concept_object_revision_creates_new_version_and_preserves_old) {
    ConceptObject v0 = ConceptObject::create(
        cid(101), "animal", make_is_a_schema(), Provenance::user("test"));

    ConceptObject v1 = v0.with_recognizer(Recognizer(make_is_a_schema()),
                                          epistemic::RevisionCause::NewEvidence,
                                          "recognizer installed");

    // New version, same lineage.
    CHECK_EQ(v1.version().lineage.value, v0.version().lineage.value);
    CHECK_EQ(v1.version().revision, 1u);

    // Old object unchanged.
    CHECK(!v0.has_recognizer());
    CHECK(v1.has_recognizer());

    // Revision record points back.
    CHECK_EQ(v1.last_revision().previous.revision, 0u);
    CHECK(v1.last_revision().cause == epistemic::RevisionCause::NewEvidence);
}

NEXUS_TEST(concept_object_shares_unchanged_components_across_versions) {
    ConceptObject v0 = ConceptObject::create(
        cid(102), "animal", make_is_a_schema(), Provenance::user("test"));

    ConceptObject v1 = v0.with_recognizer(Recognizer(make_is_a_schema()),
                                          epistemic::RevisionCause::NewEvidence,
                                          "r");
    ConceptObject v2 = v1.with_boundary(Boundary{}, epistemic::RevisionCause::NewEvidence, "b");

    // Schema pointer is the same object in all three versions: structural
    // sharing, no duplication.
    CHECK(&v0.schema() == &v1.schema());
    CHECK(&v1.schema() == &v2.schema());
    CHECK(v1.recognizer() == v2.recognizer());
}

NEXUS_TEST(concept_object_recognize_without_recognizer_abstains) {
    ConceptObject c = ConceptObject::create(
        cid(103), "animal", make_is_a_schema(), Provenance::user("test"));

    RecognitionResult r = c.recognize(make_is_a_instance(cid(1), cid(2)));
    CHECK(r.abstained());
    CHECK(r.reason == AbstainReason::OutOfDomain);
    CHECK(!r.matched());
}

NEXUS_TEST(concept_object_full_pipeline_recognize_then_infer) {
    ConceptObject c = ConceptObject::create(
        cid(104), "animal", make_is_a_schema(), Provenance::user("test"));

    InferenceRule rule = InferenceRule::create("class_of");
    rule.require_bound_role("subject");
    rule.require_relation("subject", "class", "is_a");
    rule.set_consequence("has_class", "structural");
    rule.set_consequence_subjects({"class"});

    InferenceSet set;
    set.add(rule);

    c = c.with_recognizer(Recognizer(make_is_a_schema()), epistemic::RevisionCause::NewEvidence, "r");
    c = c.with_inferences(set, epistemic::RevisionCause::NewEvidence, "i");

    Instance inst = make_is_a_instance(cid(1), cid(2));
    RecognitionResult rec = c.recognize(inst);
    CHECK(rec.matched());

    auto consequences = c.infer(rec, inst);
    CHECK_EQ(consequences.size(), 1u);
    CHECK(consequences[0].outcome == InferenceOutcome::Derived);
    CHECK_EQ(consequences[0].about.size(), 1u);
    CHECK_EQ(consequences[0].about[0].value(), 2ull);
}

NEXUS_TEST(concept_object_component_states_are_independent) {
    ConceptObject c = ConceptObject::create(
        cid(105), "animal", make_is_a_schema(), Provenance::user("test"));

    // Certify the schema, leave the recognizer exploratory.
    c.set_state(epistemic::ComponentKind::Schema, epistemic::EpistemicState::Certified);

    CHECK(c.is_certified(epistemic::ComponentKind::Schema));
    CHECK(!c.is_certified(epistemic::ComponentKind::Recognizer));
    CHECK(!c.states().all_certified());
}

// ===========================================================================
// ConceptRegistry — indexed retrieval
// ===========================================================================

NEXUS_TEST(registry_indexes_by_signature_and_role) {
    ConceptRegistry reg;

    ConceptObject a = ConceptObject::create(
        cid(200), "a", make_is_a_schema(), Provenance::user("t"));
    ConceptObject b = ConceptObject::create(
        cid(201), "b", make_is_a_schema(), Provenance::user("t"));

    reg.put(a);
    reg.put(b);

    CHECK_EQ(reg.size(), 2u);
    CHECK(reg.find(cid(200)) != nullptr);
    CHECK(reg.find(cid(999)) == nullptr);

    // Same shape -> same signature bucket.
    auto same_shape = reg.by_signature(make_is_a_schema().structural_signature());
    CHECK_EQ(same_shape.size(), 2u);

    auto by_role = reg.by_role("subject");
    CHECK_EQ(by_role.size(), 2u);

    auto by_role_type = reg.by_role_type("subject", RoleType::Entity);
    CHECK_EQ(by_role_type.size(), 2u);
}

NEXUS_TEST(registry_put_updates_index_without_stale_entries) {
    ConceptRegistry reg;

    ConceptObject v0 = ConceptObject::create(
        cid(202), "x", make_is_a_schema(), Provenance::user("t"));
    reg.put(v0);
    CHECK_EQ(reg.by_role("subject").size(), 1u);

    // New version with a different shape: old index entries must be dropped.
    ConceptSchema different = ConceptSchema::create("different");
    different.add_role(Role{"actor", RoleType::Action, Cardinality::One, true});

    ConceptObject v1 = v0.with_schema(different, epistemic::RevisionCause::NewEvidence, "reshape");
    reg.put(v1);

    CHECK_EQ(reg.by_role("subject").size(), 0u);
    CHECK_EQ(reg.by_role("actor").size(), 1u);
    CHECK_EQ(reg.size(), 1u);
}
