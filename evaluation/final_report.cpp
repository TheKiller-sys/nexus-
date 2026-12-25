#include "evaluation/final_report.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <map>
#include <sstream>

namespace nexus::evaluation {
namespace {

std::string now_stamp() {
    const auto t = std::chrono::system_clock::now();
    const auto ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(t.time_since_epoch()).count();
    return std::to_string(ms);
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

const char* level_label(int level) {
    switch (level) {
        case 0: return "sin capacidad medida";
        case 1: return "muy limitado";
        case 2: return "parcial";
        case 3: return "consistente";
        case 4: return "generaliza";
        case 5: return "robusto";
        default: return "?";
    }
}

}  // namespace

// ---------------------------------------------------------------------------
// level_for
// ---------------------------------------------------------------------------

int level_for(double accuracy) {
    if (accuracy <= 0.0) return 0;
    if (accuracy < 0.25) return 1;
    if (accuracy < 0.50) return 2;
    if (accuracy < 0.75) return 3;
    if (accuracy < 0.90) return 4;
    return 5;
}

// ---------------------------------------------------------------------------
// FinalReport
// ---------------------------------------------------------------------------

int FinalReport::overall_level() const {
    int worst = 5;
    bool any = false;
    for (const auto& d : dimensions) {
        if (d.tasks == 0) continue;
        any = true;
        worst = std::min(worst, d.level);
    }
    return any ? worst : 0;
}

double FinalReport::overall_accuracy() const {
    std::size_t total = 0;
    std::size_t passed = 0;
    for (const auto& b : batteries) {
        total += b.total();
        passed += b.passed();
    }
    if (total == 0) return 0.0;
    return static_cast<double>(passed) / static_cast<double>(total);
}

std::string FinalReport::summary() const {
    std::ostringstream os;
    os << "NEXUS — informe de evaluacion @ " << timestamp << "\n";
    os << "Nivel global: " << overall_level() << " (" << level_label(overall_level()) << ")\n";
    os << "Precision global: " << static_cast<int>(overall_accuracy() * 1000) / 10.0 << "%\n";
    os << "\nPor dimension:\n";
    for (const auto& d : dimensions) {
        os << "  " << d.dimension << ": " << d.passed << "/" << d.tasks << " ("
           << static_cast<int>(d.accuracy * 1000) / 10.0 << "%) nivel " << d.level << " ["
           << d.evidence << "]\n";
    }
    os << "\n" << stability.summary();
    return os.str();
}

std::string FinalReport::to_json() const {
    std::ostringstream os;
    os << "{\n";
    os << "  \"timestamp\": \"" << json_escape(timestamp) << "\",\n";
    os << "  \"overall_level\": " << overall_level() << ",\n";
    os << "  \"overall_accuracy\": " << overall_accuracy() << ",\n";

    os << "  \"dimensions\": [\n";
    for (std::size_t i = 0; i < dimensions.size(); ++i) {
        const auto& d = dimensions[i];
        os << "    {\"dimension\": \"" << json_escape(d.dimension) << "\", "
           << "\"tasks\": " << d.tasks << ", \"passed\": " << d.passed
           << ", \"accuracy\": " << d.accuracy << ", \"level\": " << d.level
           << ", \"evidence\": \"" << json_escape(d.evidence) << "\"}";
        if (i + 1 < dimensions.size()) os << ",";
        os << "\n";
    }
    os << "  ],\n";

    os << "  \"batteries\": [\n";
    for (std::size_t i = 0; i < batteries.size(); ++i) {
        const auto& b = batteries[i];
        os << "    {\"name\": \"" << json_escape(b.version) << "\", \"total\": " << b.total()
           << ", \"passed\": " << b.passed() << ", \"accuracy\": " << b.accuracy() << "}";
        if (i + 1 < batteries.size()) os << ",";
        os << "\n";
    }
    os << "  ],\n";

    os << "  \"stability\": " << stability.to_json();
    os << "}\n";
    return os.str();
}

std::string FinalReport::to_markdown() const {
    std::ostringstream os;
    os << "# NEXUS — Informe de evaluacion\n\n";
    os << "- Fecha (epoch ms): `" << timestamp << "`\n";
    os << "- Nivel global: **" << overall_level() << "** (" << level_label(overall_level())
       << ")\n";
    os << "- Precision global: **" << static_cast<int>(overall_accuracy() * 1000) / 10.0
       << "%**\n\n";

    os << "## Dimensiones\n\n";
    os << "| Dimension | Tareas | Aciertos | Precision | Nivel | Evidencia |\n";
    os << "|---|---|---|---|---|---|\n";
    for (const auto& d : dimensions) {
        os << "| " << d.dimension << " | " << d.tasks << " | " << d.passed << " | "
           << static_cast<int>(d.accuracy * 1000) / 10.0 << "% | " << d.level << " | "
           << d.evidence << " |\n";
    }

    os << "\n## Baterias\n\n";
    os << "| Bateria | Tareas | Aciertos | Precision |\n";
    os << "|---|---|---|---|\n";
    for (const auto& b : batteries) {
        os << "| " << b.version << " | " << b.total() << " | " << b.passed() << " | "
           << static_cast<int>(b.accuracy() * 1000) / 10.0 << "% |\n";
    }

    os << "\n## Estabilidad\n\n";
    os << "```\n" << stability.summary() << "```\n";
    return os.str();
}

// ---------------------------------------------------------------------------
// run_final_evaluation
// ---------------------------------------------------------------------------

FinalReport run_final_evaluation(std::size_t stability_cycles) {
    FinalReport report;
    report.timestamp = now_stamp();

    BenchmarkRunner runner;

    struct BatterySpec {
        const char* name;
        std::vector<BenchmarkTask> (*factory)();
    };
    const BatterySpec specs[] = {
        {"baseline", &baseline_battery},
        {"cognition", &cognition_battery},
        {"learning", &learning_battery},
        {"autonomy", &autonomy_battery},
        {"aetherlang", &aetherlang_battery},
        // Fase 8 — capacidades nuevas.
        {"generalization", &generalization_battery},
        {"code_comprehension", &code_comprehension_battery},
        {"architecture", &architecture_battery},
        {"diagnosis", &diagnosis_battery},
        {"planning", &planning_battery},
        {"synthesis", &synthesis_battery},
        {"false_positive", &false_positive_battery},
    };

    // dimension -> (tasks, passed, first battery that produced it)
    std::map<std::string, std::tuple<std::size_t, std::size_t, std::string>> acc;

    for (const auto& spec : specs) {
        BatteryReport battery = runner.run(spec.factory(), spec.name);
        report.batteries.push_back(battery);

        for (const auto& r : battery.results) {
            auto& slot = acc[r.dimension];
            std::get<0>(slot) += 1;
            if (r.valid) std::get<1>(slot) += 1;
            if (std::get<2>(slot).empty()) std::get<2>(slot) = spec.name;
        }
    }

    for (const auto& [dim, slot] : acc) {
        DimensionScore score;
        score.dimension = dim;
        score.tasks = std::get<0>(slot);
        score.passed = std::get<1>(slot);
        score.accuracy = score.tasks ? static_cast<double>(score.passed) /
                                           static_cast<double>(score.tasks)
                                     : 0.0;
        score.level = level_for(score.accuracy);
        score.evidence = std::get<2>(slot);
        report.dimensions.push_back(score);
    }

    report.stability = run_stability_suite(stability_cycles);
    return report;
}

bool write_final_report(const FinalReport& report, const std::string& path) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    if (path.size() >= 3 && path.substr(path.size() - 3) == ".md") {
        out << report.to_markdown();
    } else {
        out << report.to_json();
    }
    return static_cast<bool>(out);
}

}  // namespace nexus::evaluation
