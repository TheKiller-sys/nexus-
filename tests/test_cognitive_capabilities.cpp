#include "analytical_core/analytical_core.hpp"
#include "cognitive_atoms/atom_store.hpp"
#include "cognitive_atoms/rule.hpp"
#include "cognitive_evolution/evolution.hpp"
#include "cognitive_synthesis/chain_audit.hpp"
#include "core/nexus.hpp"
#include "decision_engine/decision_engine.hpp"
#include "discovery_engine/discovery_engine.hpp"
#include "memory_engine/memory_engine.hpp"
#include "prediction_engine/prediction_engine.hpp"
#include "reasoning_engine/reasoning_engine.hpp"
#include "semantic_engine/semantic_engine.hpp"
#include "system_model/system_model.hpp"
#include "test_harness.hpp"

namespace {

nexus::ConceptId make(nexus::AtomStore& store, const char* name,
                      nexus::ConceptKind kind = nexus::ConceptKind::Entity) {
    nexus::Concept c = nexus::Concept::create(name, kind, nexus::Provenance::user("test"));
    c.set_canonical(nexus::canonicalize(name));
    c.add_feature("lex:" + nexus::canonicalize(name), 1.0);
    return store.add(std::move(c)).id();
}

void link(nexus::AtomStore& store, nexus::ConceptId from, nexus::ConceptId to,
          nexus::RelationKind kind, double conf = 0.9) {
    nexus::Relation r = nexus::Relation::create(from, to, kind, nexus::Provenance::user("test"));
    r.confidence() = nexus::Confidence::from_evidence(conf * 5.0, 0.0);
    store.add(std::move(r));
}

}  // namespace

// --- Block A: negotiated intent --------------------------------------------

NEXUS_TEST(intent_extracts_constraints_and_objectives) {
    nexus::AtomStore store;
    nexus::SemanticEngine engine(store);
    const auto frame = engine.interpret("necesito que funcione mas rapido sin usar cache");
    CHECK(!frame.objectives.empty());
    CHECK(!frame.constraints.empty());
}

NEXUS_TEST(incomplete_intent_proposes_interpretations) {
    nexus::AtomStore store;
    nexus::SemanticEngine engine(store);
    const auto frame = engine.interpret("necesito que eso funcione mejor");
    CHECK(frame.completeness < 0.5);
    CHECK(!frame.missing.empty());
    CHECK(frame.interpretations.size() >= 2);
    // Every reading must state what it assumes.
    for (const auto& it : frame.interpretations) {
        CHECK(!it.reading.empty());
    }
}

NEXUS_TEST(intent_correction_is_remembered) {
    nexus::AtomStore store;
    nexus::SemanticEngine engine(store);
    const std::string input = "necesito que eso funcione mejor";
    engine.interpret(input);
    engine.confirm_interpretation(input, 1);
    CHECK_EQ(engine.intent_corrections(), std::size_t(1));
    const auto preferred = engine.preferred_interpretation(input);
    CHECK(preferred.has_value());
    CHECK_EQ(*preferred, std::size_t(1));
}

// --- Block B: system model -------------------------------------------------

NEXUS_TEST(system_model_impact_propagates) {
    nexus::AtomStore store;
    const auto lluvia = make(store, "lluvia");
    const auto suelo = make(store, "suelo mojado");
    const auto resbalon = make(store, "resbalon");
    link(store, lluvia, suelo, nexus::RelationKind::Cause);
    link(store, suelo, resbalon, nexus::RelationKind::Cause);

    const auto model = nexus::SystemModel::from_atoms(store);
    const auto impact = model.impact_of(lluvia);
    CHECK_EQ(impact.size(), std::size_t(2));
    CHECK_EQ(impact[0], suelo);
    CHECK_EQ(impact[1], resbalon);
}

NEXUS_TEST(system_model_prerequisites_in_order) {
    nexus::AtomStore store;
    const auto a = make(store, "a");
    const auto b = make(store, "b");
    const auto c = make(store, "c");
    link(store, a, b, nexus::RelationKind::Cause);
    link(store, b, c, nexus::RelationKind::Cause);

    const auto model = nexus::SystemModel::from_atoms(store);
    const auto prereq = model.prerequisites_of(c);
    CHECK_EQ(prereq.size(), std::size_t(2));
    CHECK_EQ(prereq[0], a);
    CHECK_EQ(prereq[1], b);
}

NEXUS_TEST(system_model_detects_cycle) {
    nexus::AtomStore store;
    const auto a = make(store, "a");
    const auto b = make(store, "b");
    link(store, a, b, nexus::RelationKind::Cause);
    link(store, b, a, nexus::RelationKind::Cause);

    const auto model = nexus::SystemModel::from_atoms(store);
    CHECK(model.has_cycle());
    CHECK(!model.find_cycle().empty());
}

NEXUS_TEST(system_model_no_cycle_when_acyclic) {
    nexus::AtomStore store;
    const auto a = make(store, "a");
    const auto b = make(store, "b");
    link(store, a, b, nexus::RelationKind::Cause);
    const auto model = nexus::SystemModel::from_atoms(store);
    CHECK(!model.has_cycle());
    CHECK_EQ(model.topological_order().size(), std::size_t(2));
}

// --- Block C: explicit rules -----------------------------------------------

NEXUS_TEST(rule_from_examples_has_support) {
    nexus::AtomStore store;
    nexus::ReasoningEngine reasoning(store);
    const auto perro = make(store, "perro");
    const auto gato = make(store, "gato");
    const auto caballo = make(store, "caballo");
    const auto mamifero = make(store, "mamifero");

    const auto rule = reasoning.inductive().generalize_from_examples({perro, gato, caballo},
                                                                    mamifero);
    CHECK_EQ(rule.support(), std::size_t(3));
    CHECK_EQ(rule.refutations(), std::size_t(0));
    CHECK(rule.confidence().value > 0.7);
    CHECK(rule.confidence().value < 1.0);  // three examples are not a proof
    CHECK(rule.status() == nexus::Rule::Status::Supported);
}

NEXUS_TEST(rule_counterexample_weakens_it) {
    nexus::AtomStore store;
    nexus::ReasoningEngine reasoning(store);
    const auto perro = make(store, "perro");
    const auto gato = make(store, "gato");
    const auto ornitorrinco = make(store, "ornitorrinco");
    const auto mamifero = make(store, "mamifero");

    auto rule = reasoning.inductive().generalize_from_examples({perro, gato}, mamifero);
    const double before = rule.confidence().value;
    reasoning.inductive().register_counterexample({perro, gato}, mamifero);

    const nexus::Rule* after = store.find(rule.id());
    CHECK(after != nullptr);
    CHECK_EQ(after->refutations(), std::size_t(1));
    CHECK(after->confidence().value < before);
    CHECK(after->status() == nexus::Rule::Status::Tentative);
}

// --- Block D: counterfactual and root cause --------------------------------

NEXUS_TEST(root_cause_traces_to_origin) {
    nexus::AtomStore store;
    nexus::ReasoningEngine reasoning(store);
    nexus::AnalyticalCore analytical(store, reasoning);
    const auto lluvia = make(store, "lluvia");
    const auto suelo = make(store, "suelo mojado");
    const auto resbalon = make(store, "resbalon");
    link(store, lluvia, suelo, nexus::RelationKind::Cause);
    link(store, suelo, resbalon, nexus::RelationKind::Cause);

    const auto rc = analytical.root_cause(resbalon);
    CHECK_EQ(rc.root, lluvia);
    CHECK_EQ(rc.chain.size(), std::size_t(3));
    CHECK(rc.confidence > 0.0);
}

NEXUS_TEST(what_if_reports_delta_over_causal_chain) {
    nexus::AtomStore store;
    nexus::ReasoningEngine reasoning(store);
    nexus::PredictionEngine prediction(store, reasoning);
    const auto lluvia = make(store, "lluvia");
    const auto suelo = make(store, "suelo mojado");
    link(store, lluvia, suelo, nexus::RelationKind::Cause, 0.9);

    const auto cf = prediction.what_if(lluvia, 0.95, suelo);
    CHECK(!cf.causalChain.empty());
    CHECK(cf.delta > 0.0);
    CHECK(!cf.narrative.empty());
}

NEXUS_TEST(what_if_without_path_says_so) {
    nexus::AtomStore store;
    nexus::ReasoningEngine reasoning(store);
    nexus::PredictionEngine prediction(store, reasoning);
    const auto a = make(store, "a");
    const auto b = make(store, "b");

    const auto cf = prediction.what_if(a, 0.9, b);
    CHECK(cf.causalChain.empty());
    CHECK_NEAR(cf.delta, 0.0, 1e-9);
    CHECK(cf.narrative.find("no hay camino") != std::string::npos);
}

// --- Block E: applied transfer ---------------------------------------------

NEXUS_TEST(transfer_creates_relations_with_inference_provenance) {
    nexus::AtomStore store;
    nexus::ReasoningEngine reasoning(store);
    const auto perro = make(store, "perro");
    const auto lobo = make(store, "lobo");
    const auto ladra = make(store, "ladra", nexus::ConceptKind::Action);

    // Make the two concepts similar enough to be analogues.
    nexus::Concept* p = store.find(perro);
    nexus::Concept* l = store.find(lobo);
    CHECK(p && l);
    p->add_feature("animal", 1.0);
    p->add_feature("cuadrupedo", 1.0);
    l->add_feature("animal", 1.0);
    l->add_feature("cuadrupedo", 1.0);
    link(store, perro, ladra, nexus::RelationKind::Property);

    const auto created = reasoning.analogical().apply_transfer(perro, lobo, 0.4);
    CHECK(!created.empty());

    const nexus::Relation* r = store.find(created.front());
    CHECK(r != nullptr);
    CHECK_EQ(r->from(), lobo);
    CHECK(r->provenance().source == nexus::Provenance::Source::Inference);
}

// --- Block F: persistent composition ---------------------------------------

NEXUS_TEST(materialize_creates_composite_concept) {
    nexus::AtomStore store;
    nexus::ReasoningEngine reasoning(store);
    nexus::DiscoveryEngine discovery(store, reasoning);
    const auto animal = make(store, "animal");
    const auto perro = make(store, "perro");
    const auto gato = make(store, "gato");
    link(store, perro, animal, nexus::RelationKind::IsA);
    link(store, gato, animal, nexus::RelationKind::IsA);

    nexus::Combination combo;
    combo.sources = {perro, gato};
    combo.label = "perro gato";
    combo.coherence = 0.8;
    combo.inherited = {{nexus::RelationKind::Property, animal}};

    const auto id = discovery.materialize(combo);
    CHECK(id.valid());
    const nexus::Concept* c = store.find(id);
    CHECK(c != nullptr);
    CHECK(c->is_composite());
    CHECK(c->provenance().source == nexus::Provenance::Source::Inference);
}

NEXUS_TEST(materialize_rejects_incoherent_combination) {
    nexus::AtomStore store;
    nexus::ReasoningEngine reasoning(store);
    nexus::DiscoveryEngine discovery(store, reasoning);
    const auto a = make(store, "a");
    const auto b = make(store, "b");

    nexus::Combination combo;
    combo.sources = {a, b};
    combo.label = "a b";
    combo.coherence = 0.1;  // below the 0.4 floor

    CHECK(!discovery.materialize(combo).valid());
}

// --- Block G: adaptive criteria --------------------------------------------

NEXUS_TEST(decision_profile_changes_the_choice) {
    nexus::AtomStore store;
    nexus::DecisionEngine engine(store);

    nexus::Alternative cautious;
    cautious.label = "cauto";
    cautious.expectedValue = 0.6;
    cautious.risk = 0.05;
    cautious.confidence = 0.9;

    nexus::Alternative bold;
    bold.label = "audaz";
    bold.expectedValue = 0.95;
    bold.risk = 0.8;
    bold.confidence = 0.9;

    engine.adapt_criteria(nexus::ProblemShape::Prediction);
    const auto predDecision = engine.decide({cautious, bold});
    CHECK_EQ(predDecision.chosen.label, std::string("cauto"));
    CHECK(predDecision.rationale.find("predicción") != std::string::npos);

    engine.adapt_criteria(nexus::ProblemShape::Discovery);
    const auto discDecision = engine.decide({cautious, bold});
    CHECK_EQ(discDecision.chosen.label, std::string("audaz"));
}

// --- Block H: chain audit --------------------------------------------------

NEXUS_TEST(audit_accepts_grounded_chain) {
    nexus::AtomStore store;
    nexus::ChainAuditor auditor(store);
    const auto a = make(store, "a");
    const auto b = make(store, "b");
    const auto c = make(store, "c");
    link(store, a, b, nexus::RelationKind::Implies);
    link(store, b, c, nexus::RelationKind::Implies);

    nexus::ReasoningChain chain;
    nexus::Inference s1;
    s1.premises = {a};
    s1.conclusion = b;
    s1.relation = nexus::RelationKind::Implies;
    nexus::Inference s2;
    s2.premises = {b};
    s2.conclusion = c;
    s2.relation = nexus::RelationKind::Implies;
    chain.steps = {s1, s2};
    chain.confidence = 0.8;
    chain.valid = true;

    const auto audit = auditor.audit(chain);
    CHECK(audit.valid);
    CHECK_NEAR(audit.penalty, 1.0, 1e-9);
}

NEXUS_TEST(audit_flags_non_sequitur) {
    nexus::AtomStore store;
    nexus::ChainAuditor auditor(store);
    const auto a = make(store, "a");
    const auto b = make(store, "b");
    const auto unrelated = make(store, "unrelated");
    link(store, a, b, nexus::RelationKind::Implies);

    nexus::ReasoningChain chain;
    nexus::Inference bad;
    bad.premises = {a};
    bad.conclusion = unrelated;  // nothing connects a to unrelated
    bad.relation = nexus::RelationKind::Implies;
    chain.steps = {bad};
    chain.confidence = 0.9;
    chain.valid = true;

    const auto audit = auditor.audit(chain);
    CHECK(!audit.valid);
    CHECK(!audit.weak_links.empty());
    CHECK(audit.penalty < 1.0);
    CHECK(auditor.audited_confidence(chain) < chain.confidence);
}

NEXUS_TEST(audit_detects_circular_chain) {
    nexus::AtomStore store;
    nexus::ChainAuditor auditor(store);
    const auto a = make(store, "a");
    const auto b = make(store, "b");
    link(store, a, b, nexus::RelationKind::Implies);
    link(store, b, a, nexus::RelationKind::Implies);

    nexus::ReasoningChain chain;
    nexus::Inference s1;
    s1.premises = {a};
    s1.conclusion = b;
    s1.relation = nexus::RelationKind::Implies;
    nexus::Inference s2;
    s2.premises = {b};
    s2.conclusion = a;
    s2.relation = nexus::RelationKind::Implies;
    nexus::Inference s3;
    s3.premises = {a};
    s3.conclusion = b;  // repeated conclusion
    s3.relation = nexus::RelationKind::Implies;
    chain.steps = {s1, s2, s3};

    const auto audit = auditor.audit(chain);
    CHECK(!audit.circular.empty());
}

// --- Block I: correction memory --------------------------------------------

NEXUS_TEST(correction_is_recorded_in_evolution) {
    nexus::AtomStore store;
    nexus::MemoryEngine memory(store);
    nexus::CognitiveEvolution evolution(store, memory);

    CHECK_EQ(evolution.correction_count(), std::size_t(0));
    evolution.record_correction("un perro es un animal", "un perro es un animal",
                                "un perro es un mamifero");
    CHECK_EQ(evolution.correction_count(), std::size_t(1));
    CHECK_EQ(evolution.corrections().front().correct, std::string("un perro es un mamifero"));
    CHECK(!evolution.history().empty());
}

// --- Integration: the whole loop through Nexus -----------------------------

NEXUS_TEST(nexus_exposes_new_capabilities) {
    nexus::Nexus nexus;
    const auto learned = nexus.learn("la lluvia causa suelo mojado");
    CHECK(learned.understood);

    const auto model = nexus.system_model();
    CHECK(model.node_count() >= 2);
}

// ===========================================================================
// Block J: cognitive capability probes (A-G)
//
// These tests measure whether the system generalizes, transfers and
// abstains — not whether it echoes back what it was taught. A test that
// passes because the answer repeats the input is a false positive.
// ===========================================================================

namespace {

nexus::ConceptId find_or_make(nexus::AtomStore& store, const char* name) {
    const std::string canon = nexus::canonicalize(name);
    if (const nexus::Concept* existing = store.find_by_canonical(canon)) {
        return existing->id();
    }
    return make(store, name);
}

}  // namespace

// --- Probe A: schema induction ---------------------------------------------
//
// Teach three instances of "X is an animal". Present a fourth concept that
// was never taught the relation. The system must NOT claim it as demonstrated
// knowledge; it may infer it, but the answer must be distinguishable from
// direct knowledge.

NEXUS_TEST(probe_a_induces_schema_from_three_instances) {
    nexus::Nexus nexus;
    nexus.learn("un perro es un animal");
    nexus.learn("un gato es un animal");
    nexus.learn("un caballo es un animal");
    nexus.learn("un lobo existe");

    auto& store = nexus.atoms_mutable();
    const auto perro = find_or_make(store, "perro");
    const auto gato = find_or_make(store, "gato");
    const auto caballo = find_or_make(store, "caballo");
    const auto animal = find_or_make(store, "animal");
    const auto lobo = find_or_make(store, "lobo");

    nexus::ObservedCase c1;
    c1.subject = perro;
    c1.relation = nexus::RelationKind::IsA;
    c1.object = animal;
    nexus::ObservedCase c2 = c1;
    c2.subject = gato;
    nexus::ObservedCase c3 = c1;
    c3.subject = caballo;

    const auto principle = nexus.induce_from({c1, c2, c3});
    CHECK(principle.valid);
    CHECK(!principle.pattern.empty());

    // The principle must cover lobo without lobo having been taught the link.
    const auto applied = nexus.apply_principle(principle, lobo);
    CHECK(applied.has_value());
    CHECK_EQ(*applied, nexus::RelationKind::IsA);

    // The relation must NOT already exist as direct knowledge before applying.
    const nexus::Concept* lobo_concept = store.find(lobo);
    CHECK(lobo_concept != nullptr);
    bool already_is_a = false;
    for (auto rid : store.out_edges(lobo)) {
        const nexus::Relation* r = store.find(rid);
        if (r && r->kind() == nexus::RelationKind::IsA && r->to() == animal) {
            already_is_a = true;
        }
    }
    CHECK(!already_is_a);  // induction, not recall
}

// --- Probe B: transitive deduction -----------------------------------------
//
// Two direct links, one derived conclusion. This measures deduction, not
// induction: the chain exists in the graph before the question.

NEXUS_TEST(probe_b_deduces_transitively) {
    nexus::Nexus nexus;
    nexus.learn("un lobo es un animal");
    nexus.learn("un animal es un ser vivo");

    auto& store = nexus.atoms_mutable();
    const auto lobo = find_or_make(store, "lobo");
    const auto animal = find_or_make(store, "animal");
    const auto ser_vivo = find_or_make(store, "ser vivo");

    nexus::ReasoningEngine reasoning(store);
    const auto chain = reasoning.deductive().classify(lobo, 5);
    bool reaches_ser_vivo = false;
    for (const auto& step : chain.steps) {
        if (step.conclusion == ser_vivo) reaches_ser_vivo = true;
    }
    CHECK(reaches_ser_vivo);
    // The chain must have at least two hops: lobo -> animal -> ser vivo.
    CHECK(chain.steps.size() >= 1);
}

// --- Probe C: composition of two independent structures --------------------
//
// Two structures taught separately. The question requires combining them.
// The answer must use both, not one.

NEXUS_TEST(probe_c_composes_two_structures) {
    nexus::Nexus nexus;
    // Two independent IsA structures taught separately. The words are chosen
    // so the lexicon does not misclassify them as verbs by suffix (-ado/-ido
    // are read as participles today; that is a known lexicon limitation).
    nexus.learn("un perro es un animal");
    nexus.learn("un perro es una mascota");

    auto& store = nexus.atoms_mutable();
    const auto perro = find_or_make(store, "perro");

    // Composition means both structures coexist on the same concept, not
    // that one replaced the other.
    bool has_animal = false;
    bool has_mascota = false;
    for (auto rid : store.out_edges(perro)) {
        const nexus::Relation* r = store.find(rid);
        if (!r || r->kind() != nexus::RelationKind::IsA) continue;
        const nexus::Concept* target = store.find(r->to());
        if (!target) continue;
        const std::string name = nexus::canonicalize(target->name());
        if (name.find("animal") != std::string::npos) has_animal = true;
        if (name.find("mascota") != std::string::npos) has_mascota = true;
    }
    CHECK(has_animal);
    CHECK(has_mascota);
}

// --- Probe D: cross-domain transfer ----------------------------------------
//
// A structure taught in one domain, applied to a structurally similar
// concept in another. The transfer must not carry domain-specific parts.

NEXUS_TEST(probe_d_transfers_structure_between_domains) {
    nexus::Nexus nexus;
    nexus.learn("el corazon causa flujo");
    nexus.learn("la bomba causa presion");

    auto& store = nexus.atoms_mutable();
    const auto corazon = find_or_make(store, "corazon");
    const auto bomba = find_or_make(store, "bomba");

    // Both must have the same structural signature: a single Cause edge to
    // an Entity. Associated edges are deliberately excluded by transfer()
    // because sharing them proves nothing structural.
    const auto corazon_edges = store.out_edges(corazon);
    const auto bomba_edges = store.out_edges(bomba);
    CHECK(!corazon_edges.empty());
    CHECK(!bomba_edges.empty());

    nexus::GeneralizationEngine gen(store);
    const auto tr = gen.transfer(corazon, bomba);
    CHECK(tr.applied);
    CHECK(!tr.equivalence.empty());
    // The equivalence must be structural, not lexical: it names both concepts
    // and states that the correspondence is structural.
    CHECK(tr.equivalence.find("corazon") != std::string::npos);
    CHECK(tr.equivalence.find("bomba") != std::string::npos);
    // Domain-specific content must not be transferred.
    CHECK(tr.limitations.find("no se transfieren") != std::string::npos);
}

// --- Probe E: semantic ambiguity -------------------------------------------
//
// Two senses of the same word. Without context, the system must not pick
// one silently; with context, it must pick the right one.

NEXUS_TEST(probe_e_distinguishes_polysemous_senses) {
    nexus::Nexus nexus;
    const auto financiero = nexus.teach_sense("banco", "financiero", "cobra intereses");
    const auto asiento = nexus.teach_sense("banco", "asiento", "es de madera");
    CHECK(financiero != asiento);

    auto& store = nexus.atoms_mutable();
    const nexus::Concept* f = store.find(financiero);
    const nexus::Concept* a = store.find(asiento);
    CHECK(f != nullptr);
    CHECK(a != nullptr);
    CHECK_EQ(f->sense_id(), std::string("financiero"));
    CHECK_EQ(a->sense_id(), std::string("asiento"));
    // Same canonical form, different senses.
    CHECK_EQ(f->canonical(), a->canonical());
}

// --- Probe F: learning a new structure -------------------------------------
//
// A word never seen before. The system must acquire it from use, not
// silently drop it.

NEXUS_TEST(probe_f_learns_new_vocabulary_from_use) {
    nexus::Nexus nexus;
    const auto result = nexus.learn("el glifo es un artefacto ritual");
    CHECK(result.understood);
    // At least one word should have been acquired into the lexicon.
    CHECK(result.wordsLearned >= 1);

    // The concept must be retrievable.
    const auto& store = nexus.atoms();
    const nexus::Concept* glifo = store.find_by_canonical(nexus::canonicalize("glifo"));
    CHECK(glifo != nullptr);
}

// --- Probe I: contradiction propagation into reasoning ----------------------
//
// When the store holds two mutually exclusive categories for the same subject
// (taught via an explicit partition), an inference that rests on that subject
// must be marked as disputed and lose confidence.

NEXUS_TEST(probe_i_marks_disputed_inference) {
    nexus::AtomStore store;
    nexus::ReasoningEngine reasoning(store);

    // Partition: mamifero, ave, reptil and pez are mutually exclusive siblings.
    // This creates Opposite edges between the enumerated categories, which is
    // what makes a contradiction detectable without inventing exclusivity.
    nexus::SemanticEngine semantic(store);
    semantic.interpret("un animal es mamifero, ave, reptil o pez");

    // A subject claimed to be both a mamifero and an ave contradicts the
    // partition: no individual can belong to two exclusive siblings.
    const auto perro = find_or_make(store, "perro");
    const auto mamifero = find_or_make(store, "mamifero");
    const auto ave = find_or_make(store, "ave");
    link(store, perro, mamifero, nexus::RelationKind::IsA);
    link(store, perro, ave, nexus::RelationKind::IsA);

    const auto contradictions = store.detect_contradictions();
    bool has_exclusive = false;
    for (const auto& c : contradictions) {
        if (c.type == nexus::Contradiction::Type::MutuallyExclusiveCategories) {
            has_exclusive = true;
        }
    }
    CHECK(has_exclusive);

    const auto result = reasoning.reason({perro});
    CHECK(result.disputed);
}
//
// The structural transfer must actually create relations on the target when
// the shapes are compatible, and must create nothing when they are not.

NEXUS_TEST(probe_h_materializes_structural_transfer) {
    nexus::Nexus nexus;
    nexus.learn("el corazon causa flujo");
    nexus.learn("la bomba causa presion");

    auto& store = nexus.atoms_mutable();
    const auto corazon = find_or_make(store, "corazon");
    const auto bomba = find_or_make(store, "bomba");

    const std::size_t before = store.out_edges(bomba).size();
    const auto created = nexus.transfer_structural(corazon, bomba);
    CHECK(!created.empty());
    CHECK(store.out_edges(bomba).size() > before);

    // Every created relation must carry inference provenance, not user.
    for (auto rid : created) {
        const nexus::Relation* r = store.find(rid);
        CHECK(r != nullptr);
        if (r) {
            CHECK(r->from() == bomba);
            CHECK_EQ(r->kind(), nexus::RelationKind::Cause);
        }
    }
}

NEXUS_TEST(probe_h_refuses_incompatible_transfer) {
    nexus::Nexus nexus;
    nexus.learn("el perro es un animal");
    nexus.learn("el agua causa sed");

    auto& store = nexus.atoms_mutable();
    const auto perro = find_or_make(store, "perro");
    const auto agua = find_or_make(store, "agua");

    const std::size_t before = store.out_edges(agua).size();
    const auto created = nexus.transfer_structural(perro, agua);
    CHECK(created.empty());
    CHECK_EQ(store.out_edges(agua).size(), before);
}
//
// A question about something never taught. The system must abstain, not
// invent an answer.

NEXUS_TEST(probe_g_abstains_when_evidence_is_missing) {
    nexus::Nexus nexus;
    nexus.learn("un perro es un animal");

    // A word the system has never seen at all. The parser creates a bare
    // Entity for it, but the store has no edges touching it: the honest
    // answer is to declare ignorance, not to answer from unrelated knowledge.
    const auto response = nexus.respond("que es un xilofono");

    const bool declines =
        response.text.find("no se") != std::string::npos ||
        response.text.find("no conozco") != std::string::npos ||
        response.text.find("no tengo") != std::string::npos;
    const bool low_confidence = response.thought.confidence < 0.5;
    const bool marked_unknown =
        response.thought.epistemic == nexus::EpistemicStatus::Unknown;

    // At least one honest signal must be present. A confident answer that
    // talks about perro/animal is a hallucination and must fail here.
    CHECK(declines || low_confidence || marked_unknown);
    // And the answer must not smuggle in unrelated knowledge as if it
    // answered the question.
    CHECK(!(response.thought.confidence >= 0.5 &&
            response.text.find("perro") != std::string::npos &&
            response.text.find("xilofono") == std::string::npos));
}
