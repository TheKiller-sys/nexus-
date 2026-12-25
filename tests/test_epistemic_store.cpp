#include "epistemic_test_helpers.hpp"

using namespace nexus;
using namespace nexus::epistemic;
using namespace nexus::test::epistemic;

NEXUS_TEST(epistemic_version_identity_is_stable_across_revisions) {
    EpistemicStore store;
    ConceptId anchor = make_anchor(1001);

    KnowledgeVersion v0 = store.record_exploratory(
        anchor, ComponentKind::Schema, "schema-v0", prov_user(), Confidence{0.6, 1.0, 0.0});

    CHECK(v0.valid());
    CHECK_EQ(v0.revision, 0u);

    KnowledgeVersion v1 = store.revise(v0,
                                       ComponentKind::Schema,
                                       "schema-v1",
                                       EpistemicState::Exploratory,
                                       RevisionCause::NewEvidence,
                                       "new observation",
                                       {});
    CHECK(v1.valid());
    CHECK_EQ(v1.revision, 1u);
    CHECK_EQ(v1.lineage.value, v0.lineage.value);

    // Both versions remain readable: nothing was destroyed.
    const Snapshot* s0 = store.find(v0);
    const Snapshot* s1 = store.find(v1);
    CHECK(s0 != nullptr);
    CHECK(s1 != nullptr);
    CHECK_EQ(s0->payload, std::string("schema-v0"));
    CHECK_EQ(s1->payload, std::string("schema-v1"));
}

NEXUS_TEST(epistemic_snapshot_is_immutable_after_revision) {
    EpistemicStore store;
    ConceptId anchor = make_anchor(1002);

    KnowledgeVersion v0 = store.record_exploratory(
        anchor, ComponentKind::Recognizer, "r0", prov_user(), Confidence{0.5, 0.0, 0.0});
    const Snapshot* before = store.find(v0);
    CHECK(before != nullptr);
    std::string payload_before = before->payload;
    EpistemicState state_before = before->state;

    (void)store.revise(v0,
                       ComponentKind::Recognizer,
                       "r1",
                       EpistemicState::Supported,
                       RevisionCause::NewEvidence,
                       "more evidence",
                       {});

    const Snapshot* after = store.find(v0);
    CHECK(after != nullptr);
    CHECK_EQ(after->payload, payload_before);
    CHECK(after->state == state_before);
}

NEXUS_TEST(epistemic_revision_record_captures_previous_and_cause) {
    EpistemicStore store;
    ConceptId anchor = make_anchor(1003);

    KnowledgeVersion v0 = store.record_exploratory(
        anchor, ComponentKind::Inference, "i0", prov_user(), Confidence{0.4, 0.0, 0.0});
    KnowledgeVersion v1 = store.revise(v0,
                                       ComponentKind::Inference,
                                       "i1",
                                       EpistemicState::Exploratory,
                                       RevisionCause::Contradiction,
                                       "counterexample found",
                                       {ConceptId{777}});

    const RevisionRecord* rec = store.chain(v0.lineage)->record_at(v1);
    CHECK(rec != nullptr);
    CHECK(rec->cause == RevisionCause::Contradiction);
    CHECK_EQ(rec->previous.revision, 0u);
    CHECK_EQ(rec->previous.lineage.value, v0.lineage.value);
    CHECK_EQ(rec->evidence.size(), 1u);
    CHECK_EQ(rec->evidence[0].value(), 777ull);
    CHECK_EQ(rec->changed_components.size(), 1u);
    CHECK(rec->changed_components[0] == ComponentKind::Inference);
}

NEXUS_TEST(epistemic_promotion_creates_new_lineage_and_preserves_source) {
    EpistemicStore store;
    ConceptId anchor = make_anchor(1004);

    KnowledgeVersion exploratory = store.record_exploratory(
        anchor, ComponentKind::Schema, "schema-payload", prov_user(), Confidence{0.7, 2.0, 0.0});

    PromotionOutcome out = store.promote(exploratory,
                                         EpistemicState::Certified,
                                         RevisionCause::Promotion,
                                         "kernel verified",
                                         {ConceptId{42}});
    CHECK(out.promoted());
    CHECK(out.status == PromotionOutcome::Status::Promoted);
    CHECK(out.certified_version.valid());
    CHECK(out.certified_version.lineage.value != exploratory.lineage.value);

    // Source still exploratory.
    const Snapshot* src = store.find(exploratory);
    CHECK(src != nullptr);
    CHECK(src->state == EpistemicState::Exploratory);

    // Certified version exists with same payload.
    const Snapshot* cert = store.find(out.certified_version);
    CHECK(cert != nullptr);
    CHECK(cert->state == EpistemicState::Certified);
    CHECK_EQ(cert->payload, std::string("schema-payload"));
    CHECK_EQ(cert->anchor.value(), anchor.value());
}

NEXUS_TEST(epistemic_promotion_rejects_non_exploratory_source) {
    EpistemicStore store;
    ConceptId anchor = make_anchor(1005);

    KnowledgeVersion v0 = store.record_exploratory(
        anchor, ComponentKind::Boundary, "b0", prov_user(), Confidence{0.5, 0.0, 0.0});
    PromotionOutcome first = store.promote(
        v0, EpistemicState::Certified, RevisionCause::Promotion, "ok", {});
    CHECK(first.promoted());

    // Promoting the already certified version must be rejected.
    PromotionOutcome second = store.promote(
        first.certified_version, EpistemicState::Certified, RevisionCause::Promotion, "again", {});
    CHECK(second.status == PromotionOutcome::Status::Rejected);
}

NEXUS_TEST(epistemic_partial_promotion_keeps_other_components_exploratory) {
    EpistemicStore store;
    ConceptId anchor = make_anchor(1006);

    KnowledgeVersion schema = store.record_exploratory(
        anchor, ComponentKind::Schema, "s", prov_user(), Confidence{0.8, 3.0, 0.0});
    KnowledgeVersion mapping = store.record_exploratory(
        anchor, ComponentKind::Mapping, "pi", prov_user(), Confidence{0.3, 0.5, 0.0});

    PromotionOutcome out = store.promote(
        schema, EpistemicState::Certified, RevisionCause::Promotion, "schema verified", {});
    CHECK(out.promoted());

    // Schema now certified.
    const Snapshot* cert = store.latest_certified(anchor, ComponentKind::Schema);
    CHECK(cert != nullptr);
    CHECK(cert->state == EpistemicState::Certified);

    // Mapping still exploratory.
    const Snapshot* map_expl = store.latest_exploratory(anchor, ComponentKind::Mapping);
    CHECK(map_expl != nullptr);
    CHECK_EQ(map_expl->payload, std::string("pi"));
    CHECK(store.latest_certified(anchor, ComponentKind::Mapping) == nullptr);

    // Mapping version untouched by the promotion.
    const Snapshot* map_src = store.find(mapping);
    CHECK(map_src != nullptr);
    CHECK(map_src->state == EpistemicState::Exploratory);
}

NEXUS_TEST(epistemic_certified_cannot_be_revised_silently) {
    EpistemicStore store;
    ConceptId anchor = make_anchor(1007);

    KnowledgeVersion v0 = store.record_exploratory(
        anchor, ComponentKind::Recognizer, "r", prov_user(), Confidence{0.9, 5.0, 0.0});
    PromotionOutcome out = store.promote(
        v0, EpistemicState::Certified, RevisionCause::Promotion, "verified", {});
    CHECK(out.promoted());

    // Attempting a plain NewEvidence revision on certified must fail.
    KnowledgeVersion bad = store.revise(out.certified_version,
                                        ComponentKind::Recognizer,
                                        "r-mutated",
                                        EpistemicState::Exploratory,
                                        RevisionCause::NewEvidence,
                                        "sneaky",
                                        {});
    CHECK(!bad.valid());

    // Certified snapshot is unchanged.
    const Snapshot* cert = store.find(out.certified_version);
    CHECK(cert != nullptr);
    CHECK_EQ(cert->payload, std::string("r"));
}

NEXUS_TEST(epistemic_refutation_preserves_version_and_changes_state) {
    EpistemicStore store;
    ConceptId anchor = make_anchor(1008);

    KnowledgeVersion v0 = store.record_exploratory(
        anchor, ComponentKind::Inference, "i", prov_user(), Confidence{0.6, 1.0, 0.0});
    KnowledgeVersion refuted = store.refute(v0, "counterexample at x=3", {ConceptId{99}});
    CHECK(refuted.valid());
    CHECK_EQ(refuted.revision, 1u);

    const Snapshot* original = store.find(v0);
    CHECK(original != nullptr);
    CHECK(original->state == EpistemicState::Exploratory);

    const Snapshot* r = store.find(refuted);
    CHECK(r != nullptr);
    CHECK(r->state == EpistemicState::Refuted);
}

NEXUS_TEST(epistemic_dispute_records_both_provenances) {
    EpistemicStore store;
    ConceptId anchor = make_anchor(1009);

    KnowledgeVersion a = store.record_exploratory(
        anchor, ComponentKind::Schema, "kernel-v1-says-yes", prov_user(), Confidence{0.8, 2.0, 0.0});
    KnowledgeVersion b = store.record_exploratory(
        anchor, ComponentKind::Schema, "kernel-v2-says-no", prov_user(), Confidence{0.8, 2.0, 0.0});

    KnowledgeVersion disputed = store.dispute(a, b, "kernel version mismatch");
    CHECK(disputed.valid());

    const Snapshot* d = store.find(disputed);
    CHECK(d != nullptr);
    CHECK(d->state == EpistemicState::Disputed);

    const RevisionRecord* rec = store.chain(a.lineage)->record_at(disputed);
    CHECK(rec != nullptr);
    CHECK_EQ(rec->invalidated_versions.size(), 1u);
    CHECK_EQ(rec->invalidated_versions[0].lineage.value, b.lineage.value);
}

NEXUS_TEST(epistemic_latest_for_prefers_certified_over_exploratory) {
    EpistemicStore store;
    ConceptId anchor = make_anchor(1010);

    KnowledgeVersion exploratory = store.record_exploratory(
        anchor, ComponentKind::Schema, "expl", prov_user(), Confidence{0.5, 0.0, 0.0});
    (void)store.promote(
        exploratory, EpistemicState::Certified, RevisionCause::Promotion, "verified", {});

    const Snapshot* latest = store.latest_for(anchor, ComponentKind::Schema);
    CHECK(latest != nullptr);
    CHECK(latest->state == EpistemicState::Certified);
}

NEXUS_TEST(epistemic_history_is_ordered_and_complete) {
    EpistemicStore store;
    ConceptId anchor = make_anchor(1011);

    KnowledgeVersion v0 = store.record_exploratory(
        anchor, ComponentKind::Schema, "v0", prov_user(), Confidence{0.5, 0.0, 0.0});
    KnowledgeVersion v1 = store.revise(v0,
                                       ComponentKind::Schema,
                                       "v1",
                                       EpistemicState::Exploratory,
                                       RevisionCause::NewEvidence,
                                       "e1",
                                       {});
    KnowledgeVersion v2 = store.revise(v1,
                                       ComponentKind::Schema,
                                       "v2",
                                       EpistemicState::Exploratory,
                                       RevisionCause::NewEvidence,
                                       "e2",
                                       {});

    std::vector<RevisionRecord> hist = store.history(v0.lineage);
    CHECK_EQ(hist.size(), 3u);
    CHECK_EQ(hist[0].version.revision, 0u);
    CHECK_EQ(hist[1].version.revision, 1u);
    CHECK_EQ(hist[2].version.revision, 2u);
    CHECK(hist[0].cause == RevisionCause::Creation);
    CHECK(hist[1].cause == RevisionCause::NewEvidence);
    CHECK_EQ(hist[2].version.lineage.value, v2.lineage.value);
}

NEXUS_TEST(epistemic_unknown_lineage_revision_returns_invalid) {
    EpistemicStore store;
    KnowledgeVersion ghost{KnowledgeLineage{999999}, 0};
    KnowledgeVersion out = store.revise(ghost,
                                        ComponentKind::Schema,
                                        "x",
                                        EpistemicState::Exploratory,
                                        RevisionCause::NewEvidence,
                                        "nope",
                                        {});
    CHECK(!out.valid());
}

NEXUS_TEST(epistemic_ledgers_do_not_cross_contaminate) {
    EpistemicStore store;
    ConceptId anchor = make_anchor(1012);

    KnowledgeVersion e = store.record_exploratory(
        anchor, ComponentKind::Recognizer, "expl", prov_user(), Confidence{0.4, 0.0, 0.0});
    PromotionOutcome p = store.promote(
        e, EpistemicState::Certified, RevisionCause::Promotion, "ok", {});
    CHECK(p.promoted());

    // latest_exploratory must NOT return the certified one.
    const Snapshot* expl = store.latest_exploratory(anchor, ComponentKind::Recognizer);
    CHECK(expl != nullptr);
    CHECK(expl->state == EpistemicState::Exploratory);
    CHECK_EQ(expl->payload, std::string("expl"));

    // latest_certified must NOT return the exploratory one.
    const Snapshot* cert = store.latest_certified(anchor, ComponentKind::Recognizer);
    CHECK(cert != nullptr);
    CHECK(cert->state == EpistemicState::Certified);
}

NEXUS_TEST(epistemic_state_classification_is_correct) {
    CHECK(is_exploratory(EpistemicState::Exploratory));
    CHECK(is_exploratory(EpistemicState::Supported));
    CHECK(!is_exploratory(EpistemicState::Certified));
    CHECK(!is_exploratory(EpistemicState::Refuted));
    CHECK(!is_exploratory(EpistemicState::Disputed));
    CHECK(!is_exploratory(EpistemicState::NotEvaluable));

    CHECK(is_factual(EpistemicState::Certified));
    CHECK(!is_factual(EpistemicState::Supported));
    CHECK(!is_factual(EpistemicState::Exploratory));
}

NEXUS_TEST(epistemic_not_evaluable_reasons_are_distinct) {
    CHECK_EQ(std::string(to_string(NotEvaluableReason::LackOfExpressiveness)),
             std::string("lack_of_expressiveness"));
    CHECK_EQ(std::string(to_string(NotEvaluableReason::Undecidability)),
             std::string("undecidability"));
    CHECK_EQ(std::string(to_string(NotEvaluableReason::LackOfResources)),
             std::string("lack_of_resources"));
    CHECK_EQ(std::string(to_string(NotEvaluableReason::MissingEvidence)),
             std::string("missing_evidence"));
}
