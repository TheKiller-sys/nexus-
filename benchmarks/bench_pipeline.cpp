// Benchmark: the learn -> ask pipeline, measured in process.
//
// This exists to put numbers on the defect found in P0-1: after learn() stores
// a fact, does respond()/query() retrieve it? The CLI showed "no se que es eso"
// but the CLI spawns a process per call, so that evidence was contaminated.
// Here the same Nexus instance teaches and queries, so the measurement is real.

#include "bench_harness.hpp"

#include "core/nexus.hpp"

#include <chrono>
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

std::int64_t ms_since(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
}

std::size_t count_concepts(const nexus::AtomStore& store) {
    std::size_t n = 0;
    store.for_each_concept([&](const nexus::Concept&) { ++n; });
    return n;
}

std::size_t count_relations(const nexus::AtomStore& store) {
    std::size_t n = 0;
    store.for_each_relation([&](const nexus::Relation&) { ++n; });
    return n;
}

/// True when the response text is the honest-ignorance fallback. This is the
/// exact string the anti-hallucination guard writes (nexus.cpp:829).
bool is_ignorance(const std::string& text) {
    return text.find("no se que es eso") != std::string::npos;
}

struct Case {
    std::string teach;
    std::string ask;
    std::string subject;  // canonical subject taught, for edge lookup
};

}  // namespace

int main() {
    using namespace nexus::bench;

    std::ostringstream json;
    json << "{\n";
    json << "  \"benchmark\": \"learn_then_ask\",\n";

    // --- Part 1: does one Nexus instance retain what another call taught? ---
    {
        nexus::Nexus nx;
        const std::size_t c0 = count_concepts(nx.atoms());
        const std::size_t r0 = count_relations(nx.atoms());

        const std::vector<Case> cases = {
            {"un perro es un animal", "que es un perro", "perro"},
            {"un gato es un animal", "que es un gato", "gato"},
            {"un caballo es un animal", "que es un caballo", "caballo"},
        };

        json << "  \"in_process\": {\n";
        json << "    \"concepts_before\": " << c0 << ",\n";
        json << "    \"relations_before\": " << r0 << ",\n";

        std::ostringstream perCase;
        std::size_t retrieved = 0;
        std::size_t taught = 0;

        for (const auto& c : cases) {
            const auto tStart = Clock::now();
            const auto learned = nx.learn(c.teach);
            const std::int64_t teachMs = ms_since(tStart);

            // Did learn() actually store a relation?
            bool stored = !learned.relations.empty();
            if (stored) ++taught;

            const auto qStart = Clock::now();
            const auto response = nx.query(c.ask);
            const std::int64_t askMs = ms_since(qStart);

            const bool ignored = is_ignorance(response.text);
            if (stored && !ignored) ++retrieved;

            perCase << "    {\"teach\": \"" << json_escape(c.teach)
                    << "\", \"ask\": \"" << json_escape(c.ask)
                    << "\", \"understood\": " << (learned.understood ? "true" : "false")
                    << ", \"relations_stored\": " << learned.relations.size()
                    << ", \"teach_ms\": " << teachMs
                    << ", \"ask_ms\": " << askMs
                    << ", \"answer\": \"" << json_escape(response.text) << "\""
                    << ", \"declared_ignorance\": " << (ignored ? "true" : "false")
                    << "},\n";
        }

        json << "    \"cases\": [\n" << perCase.str() << "    ],\n";
        json << "    \"concepts_after\": " << count_concepts(nx.atoms()) << ",\n";
        json << "    \"relations_after\": " << count_relations(nx.atoms()) << ",\n";
        json << "    \"taught\": " << taught << ",\n";
        json << "    \"retrieved\": " << retrieved << ",\n";
        json << "    \"retrieval_rate\": "
             << json_number(taught ? static_cast<double>(retrieved) / taught : 0.0) << "\n";
        json << "  },\n";
    }

    // --- Part 2: does a fresh Nexus instance see prior state? ---------------
    // Two instances in one process. Neither was told to persist, so this only
    // measures whether state is process-global (it must not be). It documents
    // the isolation boundary.
    {
        nexus::Nexus a;
        a.learn("un pez es un animal");
        const std::size_t afterA = count_concepts(a.atoms());

        nexus::Nexus b;
        const std::size_t fresh = count_concepts(b.atoms());

        json << "  \"instance_isolation\": {\n";
        json << "    \"concepts_after_teach_a\": " << afterA << ",\n";
        json << "    \"concepts_in_fresh_b\": " << fresh << ",\n";
        json << "    \"isolated\": " << (afterA != fresh ? "true" : "false") << "\n";
        json << "  },\n";
    }

    // --- Part 3: cost of a single learn() and query() on a small graph ------
    {
        nexus::Nexus nx;
        const auto tStart = Clock::now();
        for (int i = 0; i < 50; ++i) {
            nx.learn("el objeto" + std::to_string(i) + " es una cosa");
        }
        const std::int64_t total = ms_since(tStart);
        json << "  \"cost\": {\n";
        json << "    \"learn_calls\": 50,\n";
        json << "    \"total_ms\": " << total << ",\n";
        json << "    \"per_call_ms\": " << json_number(total / 50.0) << "\n";
        json << "  }\n";
    }

    json << "}\n";

    const std::string report = json.str();
    std::fputs(report.c_str(), stdout);

    if (!write_report("benchmarks/out/pipeline.json", report)) {
        std::fputs("warning: could not write benchmarks/out/pipeline.json\n", stderr);
    }
    return 0;
}
