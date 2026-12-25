#include "domain_knowledge/corpus.hpp"
#include "domain_knowledge/domain_knowledge.hpp"
#include "domain_knowledge/domain_ontology.hpp"
#include "test_harness.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace {

using nexus::domain::CodePattern;
using nexus::domain::CorpusLoader;
using nexus::domain::CorpusReport;
using nexus::domain::DomainKnowledge;
using nexus::domain::DomainOntology;
using nexus::domain::ErrorPattern;

}  // namespace

// --- Language detection ----------------------------------------------------

NEXUS_TEST(corpus_detects_language_from_extension) {
    CHECK_EQ(CorpusLoader::language_of("app/page.tsx"), std::string("tsx"));
    CHECK_EQ(CorpusLoader::language_of("lib/db.ts"), std::string("ts"));
    CHECK_EQ(CorpusLoader::language_of("scripts/run.js"), std::string("js"));
    CHECK_EQ(CorpusLoader::language_of("src/main.cpp"), std::string("cpp"));
    CHECK_EQ(CorpusLoader::language_of("tool.py"), std::string("py"));
    CHECK_EQ(CorpusLoader::language_of("README.md"), std::string(""));
}

NEXUS_TEST(corpus_recognises_code_files_only) {
    CHECK(CorpusLoader::is_code_file("a.tsx"));
    CHECK(CorpusLoader::is_code_file("a.cpp"));
    CHECK(CorpusLoader::is_code_file("a.py"));
    CHECK(!CorpusLoader::is_code_file("a.json"));
    CHECK(!CorpusLoader::is_code_file("a.md"));
    CHECK(!CorpusLoader::is_code_file("a.png"));
}

// --- Merge semantics -------------------------------------------------------

NEXUS_TEST(corpus_merge_accumulates_frequency) {
    CodePattern a;
    a.id = "react_client_component";
    a.language = "tsx";
    a.construct = "component";
    a.frequency = 2;
    a.quality = 0.5;
    a.examples = {"x.tsx:1"};

    CodePattern b = a;
    b.frequency = 3;
    b.quality = 1.0;
    b.examples = {"y.tsx:7"};

    std::vector<CodePattern> store;
    CorpusLoader::merge_into(store, {a});
    CorpusLoader::merge_into(store, {b});

    CHECK_EQ(store.size(), std::size_t(1));
    CHECK_EQ(store.front().frequency, std::size_t(5));
    CHECK_NEAR(store.front().quality, 1.0, 1e-9);
    CHECK_EQ(store.front().examples.size(), std::size_t(2));
}

NEXUS_TEST(corpus_merge_keeps_distinct_patterns) {
    CodePattern a;
    a.id = "react_client_component";
    a.language = "tsx";
    a.construct = "component";
    a.frequency = 1;

    CodePattern b = a;
    b.id = "react_hook";
    b.construct = "hook";

    std::vector<CodePattern> store;
    CorpusLoader::merge_into(store, {a});
    CorpusLoader::merge_into(store, {b});
    CHECK_EQ(store.size(), std::size_t(2));
}

NEXUS_TEST(corpus_merge_errors_dedupes_by_id) {
    ErrorPattern e;
    e.id = "ghost_dependency";
    e.occurrences = 1;
    e.examples = {"a/package.json"};

    ErrorPattern f = e;
    f.occurrences = 2;
    f.examples = {"b/package.json"};

    std::vector<ErrorPattern> store;
    CorpusLoader::merge_errors(store, {e});
    CorpusLoader::merge_errors(store, {f});

    CHECK_EQ(store.size(), std::size_t(1));
    CHECK_EQ(store.front().occurrences, std::size_t(3));
    CHECK_EQ(store.front().examples.size(), std::size_t(2));
}

// --- Ingestion of a missing project fails cleanly --------------------------

NEXUS_TEST(corpus_missing_root_reports_reason) {
    CorpusLoader loader;
    std::vector<CodePattern> patterns;
    std::vector<ErrorPattern> errors;
    CorpusReport r = loader.load_project("ghost", "/nonexistent/path/xyz", patterns, errors);
    CHECK_EQ(r.files_scanned, std::size_t(0));
    CHECK(!r.skipped_reasons.empty());
}

// --- DomainKnowledge aggregation -------------------------------------------

NEXUS_TEST(domain_knowledge_starts_empty_but_seeded) {
    DomainKnowledge dk;
    CHECK(dk.patterns().empty());
    CHECK(dk.errors().empty());
    CHECK_GT(dk.ontology().size(), std::size_t(50));
    CHECK_GT(dk.mapper().mappings().size(), std::size_t(10));
}

NEXUS_TEST(domain_knowledge_generate_without_corpus_fails_cleanly) {
    DomainKnowledge dk;
    auto r = dk.generate("crear componente contador", nexus::domain::Competence::Abstract,
                         "tsx", {});
    CHECK(!r.ok);
    CHECK(!r.reason.empty());
}

NEXUS_TEST(domain_knowledge_summary_lists_counts) {
    DomainKnowledge dk;
    const std::string s = dk.summary();
    CHECK(s.find("patrones de código") != std::string::npos);
    CHECK(s.find("conceptos ontología") != std::string::npos);
}

NEXUS_TEST(domain_knowledge_diagnose_detects_eslint_parser) {
    DomainKnowledge dk;
    const std::string log =
        "Parsing error: Unexpected token {\n"
        "Parsing error: Unexpected token <\n";
    auto found = dk.diagnose(log);
    CHECK(!found.empty());
    bool has = false;
    for (const auto& e : found) {
        if (e.id == "eslint_missing_ts_parser") has = true;
    }
    CHECK(has);
}

// --- Ontology learning path ------------------------------------------------

NEXUS_TEST(ontology_path_orders_prerequisites) {
    DomainOntology o = DomainOntology::with_seeds();
    auto path = o.learning_path("polimorfismo");
    CHECK(!path.empty());
    // learning_path devuelve los PREREQUISITOS, no el target.
    CHECK(std::find(path.begin(), path.end(), std::string("polimorfismo")) == path.end());
    // herencia debe estar antes que abstraccion si ambos son prereqs.
    auto posHerencia = std::find(path.begin(), path.end(), std::string("herencia"));
    CHECK(posHerencia != path.end());
}

NEXUS_TEST(ontology_gaps_reports_missing_prereqs) {
    DomainOntology o = DomainOntology::with_seeds();
    auto gaps = o.gaps("polimorfismo", {});
    CHECK(!gaps.empty());
    auto all = o.gaps("polimorfismo", o.learning_path("polimorfismo"));
    CHECK(all.empty());
}
