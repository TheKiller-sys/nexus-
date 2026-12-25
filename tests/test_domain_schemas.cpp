#include "test_harness.hpp"

#include "domain_knowledge/concept_schema.hpp"
#include "domain_knowledge/code_decomposer.hpp"
#include "domain_knowledge/corpus_ingestor.hpp"
#include "domain_knowledge/cross_project.hpp"
#include "domain_knowledge/schema_projector.hpp"

using namespace nexus::domain;

namespace {

const char* kTeaching =
    "Python es un lenguaje de programacion. Se usa correctamente cuando el "
    "codigo es legible, consistente y el tipado es el adecuado.";

const char* kCppSource =
    "#include <string>\n"
    "namespace demo {\n"
    "class Foo {\n"
    " public:\n"
    "  int bar(int x) {\n"
    "    if (x < 0) { return 0; }\n"
    "    return x * 2;\n"
    "  }\n"
    "};\n"
    "}\n";

}  // namespace

NEXUS_TEST(domain_schema_from_teaching_extracts_slots) {
    auto s = SchemaStore::from_teaching(kTeaching, "python");
    CHECK(s.valid());
    CHECK(s.slot("es_un") != nullptr);
    CHECK(s.slot("uso_correcto") != nullptr);
    CHECK_EQ(s.id, std::string("lenguaje_de_programacion"));
    CHECK_EQ(s.instances.size(), std::size_t{1});
    CHECK_EQ(s.instances[0], std::string("python"));
    CHECK_GT(s.confidence, 0.5);
    CHECK(s.confidence < 1.0);
}

NEXUS_TEST(domain_schema_store_merges_by_id) {
    SchemaStore store;
    store.add(SchemaStore::from_teaching(
        "Python es un lenguaje de programacion. Se usa correctamente con legibilidad.",
        "python"));
    store.add(SchemaStore::from_teaching(
        "Rust es un lenguaje de programacion. Se usa correctamente aprovechando el tipado.",
        "rust"));
    CHECK_EQ(store.size(), std::size_t{1});
    const auto* s = store.find("lenguaje_de_programacion");
    CHECK(s != nullptr);
    CHECK_EQ(s->instances.size(), std::size_t{2});
}

NEXUS_TEST(domain_schema_serialize_roundtrip) {
    SchemaStore a;
    a.add(SchemaStore::from_teaching(kTeaching, "python"));
    const std::string data = a.serialize();

    SchemaStore b;
    CHECK(b.deserialize(data));
    CHECK_EQ(b.size(), a.size());
    const auto* s = b.find("lenguaje_de_programacion");
    CHECK(s != nullptr);
    CHECK(s->slot("uso_correcto") != nullptr);
}

NEXUS_TEST(domain_decompose_reconstructs_cpp) {
    CodeDecomposer dec;
    auto file = dec.decompose("cpp", kCppSource, "demo.cpp");
    CHECK(file.reconstruction_verified);
    CHECK_EQ(file.line_count, std::size_t{10});
    CHECK(!file.units.empty());
}

NEXUS_TEST(domain_decompose_signature_abstracts_names) {
    const std::string a = CodeDecomposer::signature_of("if (x < 0.5) return ask();", "cpp");
    const std::string b = CodeDecomposer::signature_of("if (y < 0.9) return tell();", "cpp");
    CHECK_EQ(a, b);
    CHECK(a.find("if") != std::string::npos);
    CHECK(a.find("literal") != std::string::npos);
}

NEXUS_TEST(domain_decompose_detects_guard_clause) {
    const std::string src =
        "void f(int x) {\n"
        "  if (x < 0) { return; }\n"
        "}\n";
    CodeDecomposer dec;
    auto file = dec.decompose("cpp", src, "g.cpp");
    bool found = false;
    for (const auto& u : file.units) {
        if (u.construct == "guard_clause") found = true;
    }
    CHECK(found);
}

NEXUS_TEST(domain_ingest_rejects_empty_with_reason) {
    CorpusIngestor ing;
    auto ex = ing.ingest_file("vacio.cpp", "", "cpp");
    CHECK(!ex.accepted);
    CHECK_EQ(ex.quality, 0.0);
    CHECK(!ex.quality_reason.empty());
}

NEXUS_TEST(domain_ingest_accepts_valid_and_links_schemas) {
    CorpusIngestor ing;
    auto ex = ing.ingest_file("demo.cpp", kCppSource, "cpp");
    CHECK(ex.accepted);
    CHECK_GE(ex.quality, 0.7);
    CHECK(ex.decomposition.reconstruction_verified);
    CHECK(!ex.schemas.empty());
}

NEXUS_TEST(domain_projection_never_certain) {
    auto s = SchemaStore::from_teaching(kTeaching, "python");
    SchemaProjector proj;
    auto p = proj.project(s, "typescript");
    CHECK(p.confidence < 1.0);
    CHECK(!p.verified);
    CHECK(!p.differences.empty());
    CHECK_EQ(p.source_schema, s.id);
}

NEXUS_TEST(domain_projection_unknown_domain_declares_gaps) {
    auto s = SchemaStore::from_teaching(
        "Python es un lenguaje de programacion. Se usa correctamente con legibilidad.",
        "python");
    SchemaProjector proj;
    auto p = proj.project(s, "cobol");
    CHECK(!p.unknown.empty());
    CHECK(p.confidence < 0.6);
}

NEXUS_TEST(domain_projection_confirm_and_refute) {
    auto s = SchemaStore::from_teaching(kTeaching, "python");
    SchemaProjector proj;
    auto p = proj.project(s, "typescript");
    const double before = p.confidence;

    SchemaProjector::confirm(p);
    CHECK(p.verified);
    CHECK_GT(p.confidence, before);

    SchemaProjector::refute(p, s, "any a veces es correcto para interoperar");
    CHECK(!p.verified);
    CHECK(p.confidence < before);
    CHECK(!s.exceptions.empty());
}

NEXUS_TEST(domain_audit_rejects_projection_without_differences) {
    Projection p;
    p.source_schema = "x";
    p.target_domain = "y";
    p.confidence = 0.9;
    p.rationale = "algo";
    SchemaSlot sl;
    sl.name = "es_un";
    sl.value = "cosa";
    p.projected_slots.push_back(sl);
    auto a = ProjectionAuditor::audit(p);
    CHECK(!a.valid);
    CHECK(!a.weak_links.empty());
}

NEXUS_TEST(domain_audit_accepts_sound_projection) {
    auto s = SchemaStore::from_teaching(kTeaching, "python");
    SchemaProjector proj;
    auto p = proj.project(s, "typescript");
    auto a = ProjectionAuditor::audit(p);
    CHECK(a.valid);
}

NEXUS_TEST(domain_cross_project_reuse_accumulates_sources) {
    CrossProjectReuse reuse;
    CodePattern p;
    p.id = "cpp_class";
    p.language = "cpp";
    reuse.register_pattern(p, "nexus");
    reuse.register_pattern(p, "otro");
    CHECK_EQ(reuse.size(), std::size_t{1});
    CHECK_EQ(reuse.patterns()[0].source_projects.size(), std::size_t{2});

    reuse.register_use("cpp_class", true);
    reuse.register_use("cpp_class", true);
    CHECK_EQ(reuse.patterns()[0].successes, std::size_t{2});
    CHECK_GT(reuse.patterns()[0].effective_confidence(0.7), 0.7);
}

NEXUS_TEST(domain_cross_project_adds_projection) {
    CrossProjectReuse reuse;
    CodePattern p;
    p.id = "guard";
    p.language = "cpp";
    reuse.register_pattern(p, "nexus");

    auto s = SchemaStore::from_teaching(kTeaching, "python");
    SchemaProjector proj;
    auto pr = proj.project(s, "typescript");
    reuse.add_projection("guard", pr);
    CHECK_EQ(reuse.patterns()[0].projections.size(), std::size_t{1});
    CHECK_EQ(reuse.patterns()[0].target_languages.size(), std::size_t{2});
}
