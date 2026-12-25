#include "evaluation/stability.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>

#include "core/nexus.hpp"

namespace nexus::evaluation {
namespace {

double ms_since(std::chrono::steady_clock::time_point start) {
    const auto end = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::milli>(end - start).count();
}

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    out += ' ';
                } else {
                    out += c;
                }
        }
    }
    return out;
}

/// Feeds `n` distinct facts into one Nexus and returns the elapsed ms.
double teach_batch(Nexus& nexus, std::size_t n) {
    const auto start = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < n; ++i) {
        const std::string fact = "un concepto" + std::to_string(i) + " es una entidad";
        (void)nexus.respond(fact);
    }
    return ms_since(start);
}

}  // namespace

// ---------------------------------------------------------------------------
// StabilityReport
// ---------------------------------------------------------------------------

std::string StabilityReport::summary() const {
    std::ostringstream os;
    os << "NEXUS stability report\n";

    os << "Timings:\n";
    for (const auto& t : timings) {
        os << "  " << t.operation << ": mean " << t.mean_ms << " ms, max " << t.max_ms
           << " ms over " << t.repetitions << " reps\n";
    }

    os << "Scaling (query cost vs knowledge size):\n";
    for (const auto& p : scaling) {
        os << "  " << p.concepts << " concepts / " << p.relations << " relations: "
           << p.mean_query_ms << " ms per query\n";
    }

    os << "Save/load round trip: " << (round_trip.ok ? "OK" : "FAILED");
    if (!round_trip.ok && !round_trip.reason.empty()) os << " (" << round_trip.reason << ")";
    os << "\n";
    os << "  concepts " << round_trip.concepts_before << " -> " << round_trip.concepts_after
       << ", relations " << round_trip.relations_before << " -> "
       << round_trip.relations_after << "\n";
    os << "  answer preserved: " << (round_trip.answer_preserved ? "yes" : "no") << "\n";
    os << "  before: [" << round_trip.answer_before << "]\n";
    os << "  after:  [" << round_trip.answer_after << "]\n";

    os << "Reproducibility: " << (reproducibility.ok ? "OK" : "FAILED");
    if (!reproducibility.ok && !reproducibility.reason.empty()) {
        os << " (" << reproducibility.reason << ")";
    }
    os << "\n";
    os << "  differing turns: " << reproducibility.differing_turns << " of "
       << reproducibility.first.size() << "\n";

    return os.str();
}

std::string StabilityReport::to_json() const {
    std::ostringstream os;
    os << "{\n";

    os << "  \"timings\": [\n";
    for (std::size_t i = 0; i < timings.size(); ++i) {
        const auto& t = timings[i];
        os << "    {\"operation\": \"" << json_escape(t.operation) << "\", "
           << "\"repetitions\": " << t.repetitions << ", "
           << "\"total_ms\": " << t.total_ms << ", "
           << "\"mean_ms\": " << t.mean_ms << ", "
           << "\"max_ms\": " << t.max_ms << "}";
        if (i + 1 < timings.size()) os << ",";
        os << "\n";
    }
    os << "  ],\n";

    os << "  \"scaling\": [\n";
    for (std::size_t i = 0; i < scaling.size(); ++i) {
        const auto& p = scaling[i];
        os << "    {\"concepts\": " << p.concepts << ", \"relations\": " << p.relations
           << ", \"mean_query_ms\": " << p.mean_query_ms << "}";
        if (i + 1 < scaling.size()) os << ",";
        os << "\n";
    }
    os << "  ],\n";

    os << "  \"round_trip\": {\"ok\": " << (round_trip.ok ? "true" : "false")
       << ", \"concepts_before\": " << round_trip.concepts_before
       << ", \"concepts_after\": " << round_trip.concepts_after
       << ", \"relations_before\": " << round_trip.relations_before
       << ", \"relations_after\": " << round_trip.relations_after
       << ", \"answer_preserved\": " << (round_trip.answer_preserved ? "true" : "false")
       << ", \"answer_before\": \"" << json_escape(round_trip.answer_before) << "\""
       << ", \"answer_after\": \"" << json_escape(round_trip.answer_after) << "\"},\n";

    os << "  \"reproducibility\": {\"ok\": " << (reproducibility.ok ? "true" : "false")
       << ", \"differing_turns\": " << reproducibility.differing_turns
       << ", \"turns\": " << reproducibility.first.size() << "}\n";

    os << "}\n";
    return os.str();
}

// ---------------------------------------------------------------------------
// run_stability_suite
// ---------------------------------------------------------------------------

StabilityReport run_stability_suite(std::size_t learning_cycles) {
    StabilityReport report;

    // --- 1. Cost of one teach and one query, measured over many cycles. ------
    {
        Nexus nexus;
        TimingSample teach;
        teach.operation = "respond(assertion)";
        TimingSample query;
        query.operation = "respond(question)";

        const auto overall = std::chrono::steady_clock::now();

        double teach_total = 0.0;
        double teach_max = 0.0;
        double query_total = 0.0;
        double query_max = 0.0;

        for (std::size_t i = 0; i < learning_cycles; ++i) {
            const std::string fact = "un sujeto" + std::to_string(i) + " es una entidad";
            auto t0 = std::chrono::steady_clock::now();
            (void)nexus.respond(fact);
            const double dt = ms_since(t0);
            teach_total += dt;
            teach_max = std::max(teach_max, dt);

            auto q0 = std::chrono::steady_clock::now();
            (void)nexus.respond("que es una entidad");
            const double dq = ms_since(q0);
            query_total += dq;
            query_max = std::max(query_max, dq);
        }

        report.peak_build_ms = ms_since(overall);

        teach.repetitions = learning_cycles;
        teach.total_ms = teach_total;
        teach.mean_ms = learning_cycles ? teach_total / static_cast<double>(learning_cycles) : 0.0;
        teach.max_ms = teach_max;
        report.timings.push_back(teach);

        query.repetitions = learning_cycles;
        query.total_ms = query_total;
        query.mean_ms = learning_cycles ? query_total / static_cast<double>(learning_cycles) : 0.0;
        query.max_ms = query_max;
        report.timings.push_back(query);
    }

    // --- 2. Scaling: query cost as knowledge grows. -------------------------
    for (const std::size_t size : {std::size_t{100}, std::size_t{500},
                                   std::size_t{1000}, std::size_t{2000}}) {
        Nexus nexus;
        (void)teach_batch(nexus, size);

        constexpr std::size_t kQueries = 20;
        const auto start = std::chrono::steady_clock::now();
        for (std::size_t i = 0; i < kQueries; ++i) {
            (void)nexus.respond("que es una entidad");
        }
        const double total = ms_since(start);

        ScalingPoint point;
        point.concepts = nexus.atoms().concept_count();
        point.relations = nexus.atoms().relation_count();
        point.mean_query_ms = total / static_cast<double>(kQueries);
        report.scaling.push_back(point);
    }

    // --- 3. Save / load round trip. -----------------------------------------
    {
        Nexus before;
        (void)before.respond("un perro es un animal");
        (void)before.respond("un animal es un ser vivo");
        const std::string answer_before = before.respond("un perro es un ser vivo").text;

        RoundTripResult rt;
        rt.concepts_before = before.atoms().concept_count();
        rt.relations_before = before.atoms().relation_count();
        rt.answer_before = answer_before;

        const std::string blob = before.save();
        if (blob.empty()) {
            rt.ok = false;
            rt.reason = "save() produced empty state";
        } else {
            // load() merges onto the bootstrap ontology, so a fresh Nexus
            // already holds concepts the saved state also contains. Compare
            // against the post-load count of an identically bootstrapped
            // instance, not against zero.
            Nexus baseline;
            const std::size_t base_concepts = baseline.atoms().concept_count();
            const std::size_t base_relations = baseline.atoms().relation_count();

            Nexus after;
            if (!after.load(blob)) {
                rt.ok = false;
                rt.reason = "load() rejected the saved state";
            } else {
                rt.concepts_after = after.atoms().concept_count();
                rt.relations_after = after.atoms().relation_count();
                rt.answer_after = after.respond("un perro es un ser vivo").text;
                rt.answer_preserved = (rt.answer_before == rt.answer_after);
                // The saved state must ADD to the bootstrap, never lose it.
                const bool grew = rt.concepts_after >= base_concepts &&
                                  rt.relations_after >= base_relations &&
                                  rt.concepts_after >= rt.concepts_before;
                rt.ok = grew && rt.answer_preserved;
                if (!rt.ok) rt.reason = "state shrank or answer changed across save/load";
            }
        }
        report.round_trip = rt;
    }

    // --- 4. Reproducibility: same script twice, compare turn by turn. -------
    {
        const std::vector<std::string> script = {
            "un perro es un animal",
            "un animal es un ser vivo",
            "un perro es un ser vivo",
            "que es un perro",
            "la lluvia causa suelo mojado",
            "que causa la lluvia",
        };

        auto run_script = [&script]() {
            Nexus nexus;
            std::vector<std::string> out;
            out.reserve(script.size());
            for (const auto& line : script) out.push_back(nexus.respond(line).text);
            return out;
        };

        ReproducibilityResult rr;
        rr.first = run_script();
        rr.second = run_script();
        for (std::size_t i = 0; i < rr.first.size() && i < rr.second.size(); ++i) {
            if (rr.first[i] != rr.second[i]) ++rr.differing_turns;
        }
        rr.ok = rr.differing_turns == 0 && rr.first.size() == rr.second.size();
        if (!rr.ok) rr.reason = "outputs differ across identical runs";
        report.reproducibility = rr;
    }

    return report;
}

bool write_stability_report(const StabilityReport& report, const std::string& path) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << report.to_json();
    return static_cast<bool>(out);
}

}  // namespace nexus::evaluation
