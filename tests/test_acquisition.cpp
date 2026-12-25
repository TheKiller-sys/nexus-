#include "test_harness.hpp"

#include "acquisition/acquisition_cycle.hpp"
#include "acquisition/observation.hpp"
#include "acquisition/pattern_miner.hpp"
#include "concept_model/concept_object.hpp"
#include "core/types.hpp"

#include <string>
#include <vector>

using namespace nexus;
using namespace nexus::acquisition;

namespace {

Observation make_is_a_observation(std::uint64_t id,
                                  std::uint64_t subject,
                                  std::uint64_t klass) {
    Observation o;
    o.id = ConceptId{id};
    o.provenance = Provenance::observation("test");
    o.nodes.push_back(Observation::Node{ConceptId{subject}, ConceptKind::Entity, "s"});
    o.nodes.push_back(Observation::Node{ConceptId{klass}, ConceptKind::Entity, "k"});
    o.edges.push_back(Observation::Edge{ConceptId{subject}, ConceptId{klass}, "is_a"});
    return o;
}

Observation make_two_edge_observation(std::uint64_t id,
                                      std::uint64_t a,
                                      std::uint64_t b,
                                      std::uint64_t c) {
    Observation o;
    o.id = ConceptId{id};
    o.provenance = Provenance::observation("test");
    o.nodes.push_back(Observation::Node{ConceptId{a}, ConceptKind::Entity, "a"});
    o.nodes.push_back(Observation::Node{ConceptId{b}, ConceptKind::Entity, "b"});
    o.nodes.push_back(Observation::Node{ConceptId{c}, ConceptKind::Entity, "c"});
    o.edges.push_back(Observation::Edge{ConceptId{a}, ConceptId{b}, "is_a"});
    o.edges.push_back(Observation::Edge{ConceptId{b}, ConceptId{c}, "is_a"});
    return o;
}

}  // namespace

// ===========================================================================
// PatternMiner — shape, not frequency
// ===========================================================================

NEXUS_TEST(miner_finds_recurring_shape_across_distinct_concepts) {
    // Three observations with completely different concept ids but identical
    // shape. A frequency counter would see six unrelated nodes; the miner must
    // see one recurring structure.
    std::vector<Observation> obs = {
        make_is_a_observation(1, 100, 200),
        make_is_a_observation(2, 300, 400),
        make_is_a_observation(3, 500, 600),
    };

    PatternMiner miner;
    auto patterns = miner.mine(obs);

    CHECK_EQ(patterns.size(), 1u);
    CHECK_EQ(patterns[0].supporting_observations.size(), 3u);
    CHECK_EQ(patterns[0].roles.size(), 2u);
    CHECK_EQ(patterns[0].relations.size(), 1u);
    CHECK_EQ(patterns[0].relations[0].relation_kind, std::string("is_a"));
}

NEXUS_TEST(miner_does_not_group_different_shapes) {
    std::vector<Observation> obs = {
        make_is_a_observation(1, 100, 200),
        make_is_a_observation(2, 300, 400),
        make_two_edge_observation(3, 500, 600, 700),  // different shape
    };

    PatternMiner miner;
    auto patterns = miner.mine(obs);

    // Two distinct shapes: the 2-node one (support 2) and the 3-node one
    // (support 1, below min_support so not reported).
    CHECK_EQ(patterns.size(), 1u);
    CHECK_EQ(patterns[0].supporting_observations.size(), 2u);
}

NEXUS_TEST(miner_respects_min_support) {
    std::vector<Observation> obs = {
        make_is_a_observation(1, 100, 200),
        make_two_edge_observation(2, 300, 400, 500),
    };

    MiningConfig cfg;
    cfg.min_support = 2;
    PatternMiner miner(cfg);
    auto patterns = miner.mine(obs);

    // No shape repeats -> nothing reported.
    CHECK_EQ(patterns.size(), 0u);
}

NEXUS_TEST(miner_records_near_misses_as_contrast) {
    // Two identical shapes plus one that differs by a single element.
    Observation near = make_is_a_observation(3, 500, 600);
    near.edges.clear();  // missing the is_a edge -> distance 1

    std::vector<Observation> obs = {
        make_is_a_observation(1, 100, 200),
        make_is_a_observation(2, 300, 400),
        near,
    };

    PatternMiner miner;
    auto patterns = miner.mine(obs);

    CHECK_EQ(patterns.size(), 1u);
    CHECK(patterns[0].has_contrast());
    CHECK_EQ(patterns[0].near_miss_observations.size(), 1u);
    CHECK_EQ(patterns[0].near_miss_observations[0].value(), 3ull);
}

NEXUS_TEST(miner_reports_total_examined_for_support_ratio) {
    std::vector<Observation> obs = {
        make_is_a_observation(1, 100, 200),
        make_is_a_observation(2, 300, 400),
        make_two_edge_observation(3, 500, 600, 700),
        make_two_edge_observation(4, 800, 900, 1000),
    };

    PatternMiner miner;
    auto patterns = miner.mine(obs);
    CHECK(!patterns.empty());
    for (const auto& p : patterns) {
        CHECK_EQ(p.total_examined, 4u);
    }
}

NEXUS_TEST(miner_is_deterministic) {
    std::vector<Observation> obs = {
        make_is_a_observation(1, 100, 200),
        make_is_a_observation(2, 300, 400),
        make_two_edge_observation(3, 500, 600, 700),
        make_two_edge_observation(4, 800, 900, 1000),
    };

    PatternMiner miner;
    auto a = miner.mine(obs);
    auto b = miner.mine(obs);

    CHECK_EQ(a.size(), b.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        CHECK_EQ(a[i].shape_signature, b[i].shape_signature);
        CHECK_EQ(a[i].supporting_observations.size(), b[i].supporting_observations.size());
    }
}

// ===========================================================================
// AcquisitionCycle — producing concepts that were never programmed
// ===========================================================================

NEXUS_TEST(acquisition_produces_candidate_from_recurring_structure) {
    std::vector<Observation> obs = {
        make_is_a_observation(1, 100, 200),
        make_is_a_observation(2, 300, 400),
        make_is_a_observation(3, 500, 600),
        // Contrast case so the pattern is testable.
        [] {
            Observation o = make_is_a_observation(4, 700, 800);
            o.edges.clear();
            return o;
        }(),
    };

    AcquisitionCycle cycle;
    auto result = cycle.run(obs);

    CHECK_EQ(result.observations_examined, 4u);
    CHECK(!result.candidates.empty());

    const auto& c = result.candidates[0];
    CHECK(c.has_recognizer());
    CHECK(c.has_boundary());
    // Everything produced is exploratory, never certified.
    CHECK(!c.is_certified(epistemic::ComponentKind::Schema));
    CHECK(!c.is_certified(epistemic::ComponentKind::Recognizer));
}

NEXUS_TEST(acquisition_candidate_recognizer_works_on_new_instance) {
    std::vector<Observation> obs = {
        make_is_a_observation(1, 100, 200),
        make_is_a_observation(2, 300, 400),
        make_is_a_observation(3, 500, 600),
        [] {
            Observation o = make_is_a_observation(4, 700, 800);
            o.edges.clear();
            return o;
        }(),
    };

    AcquisitionCycle cycle;
    auto result = cycle.run(obs);
    CHECK(!result.candidates.empty());

    const auto& c = result.candidates[0];

    // Build an instance the cycle never saw, matching the learned shape.
    concept_model::Instance fresh;
    fresh.role_fillers["r0"] = {ConceptId{9000}};
    fresh.role_fillers["r1"] = {ConceptId{9001}};
    fresh.edges.push_back(concept_model::Instance::Edge{ConceptId{9000}, ConceptId{9001}, "is_a"});
    fresh.kinds[ConceptId{9000}] = ConceptKind::Entity;
    fresh.kinds[ConceptId{9001}] = ConceptKind::Entity;

    auto rec = c.recognize(fresh);
    CHECK(rec.matched());
}

NEXUS_TEST(acquisition_candidate_rejects_instance_missing_structure) {
    std::vector<Observation> obs = {
        make_is_a_observation(1, 100, 200),
        make_is_a_observation(2, 300, 400),
        make_is_a_observation(3, 500, 600),
        [] {
            Observation o = make_is_a_observation(4, 700, 800);
            o.edges.clear();
            return o;
        }(),
    };

    AcquisitionCycle cycle;
    auto result = cycle.run(obs);
    CHECK(!result.candidates.empty());

    const auto& c = result.candidates[0];

    // Same nodes, no relation: must be rejected.
    concept_model::Instance broken;
    broken.role_fillers["r0"] = {ConceptId{9000}};
    broken.role_fillers["r1"] = {ConceptId{9001}};
    broken.kinds[ConceptId{9000}] = ConceptKind::Entity;
    broken.kinds[ConceptId{9001}] = ConceptKind::Entity;

    auto rec = c.recognize(broken);
    CHECK(rec.rejected());
}

NEXUS_TEST(acquisition_rejects_pattern_without_contrast) {
    // Three identical observations, no near-miss. The pattern is untested.
    std::vector<Observation> obs = {
        make_is_a_observation(1, 100, 200),
        make_is_a_observation(2, 300, 400),
        make_is_a_observation(3, 500, 600),
    };

    AcquisitionCycle cycle;
    auto result = cycle.run(obs);

    CHECK(result.candidates.empty());
    CHECK(!result.rejected.empty());
    CHECK_EQ(result.rejected[0].reason, std::string("no contrast cases; pattern is untested"));
}

NEXUS_TEST(acquisition_boundary_is_not_marked_exhausted) {
    std::vector<Observation> obs = {
        make_is_a_observation(1, 100, 200),
        make_is_a_observation(2, 300, 400),
        make_is_a_observation(3, 500, 600),
        [] {
            Observation o = make_is_a_observation(4, 700, 800);
            o.edges.clear();
            return o;
        }(),
    };

    AcquisitionCycle cycle;
    auto result = cycle.run(obs);
    CHECK(!result.candidates.empty());

    const auto& b = result.candidates[0].boundary();
    CHECK(b->has_been_searched());
    // Critical: the cycle examined a handful of observations, it did NOT
    // exhaust the space. The boundary must say so.
    CHECK(!b->search_exhausted());
    CHECK(!b->searched_and_clean());
}

NEXUS_TEST(acquisition_never_certifies_anything) {
    std::vector<Observation> obs = {
        make_is_a_observation(1, 100, 200),
        make_is_a_observation(2, 300, 400),
        make_is_a_observation(3, 500, 600),
        [] {
            Observation o = make_is_a_observation(4, 700, 800);
            o.edges.clear();
            return o;
        }(),
    };

    AcquisitionCycle cycle;
    auto result = cycle.run(obs);

    for (const auto& c : result.candidates) {
        CHECK(!c.is_certified(epistemic::ComponentKind::Schema));
        CHECK(!c.is_certified(epistemic::ComponentKind::Recognizer));
        CHECK(!c.is_certified(epistemic::ComponentKind::Boundary));
        CHECK(!c.states().all_certified());
    }
}

NEXUS_TEST(acquisition_handles_empty_input) {
    AcquisitionCycle cycle;
    auto result = cycle.run({});
    CHECK_EQ(result.observations_examined, 0u);
    CHECK(result.candidates.empty());
    CHECK_EQ(result.patterns_found, 0u);
}
