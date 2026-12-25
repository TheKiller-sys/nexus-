#include <iostream>
#include <string>

#include "evaluation/aetherlang.hpp"
#include "evaluation/benchmark.hpp"
#include "evaluation/final_report.hpp"
#include "evaluation/stability.hpp"

namespace {

void usage() {
    std::cout << "nexus_eval — NEXUS evaluation harness\n"
                 "\n"
                 "Usage:\n"
                 "  nexus_eval baseline    run the baseline battery\n"
                 "  nexus_eval cognition   run the cognition battery\n"
                 "  nexus_eval learning    run the learning battery\n"
                 "  nexus_eval autonomy    run the autonomy battery\n"
                 "  nexus_eval aetherlang  run the AetherLang battery\n"
                 "  nexus_eval generalization  run the generalization battery (F8)\n"
                 "  nexus_eval code        run the code comprehension battery (F8)\n"
                 "  nexus_eval architecture run the architecture battery (F8)\n"
                 "  nexus_eval diagnosis   run the diagnosis battery (F8)\n"
                 "  nexus_eval planning    run the planning battery (F8)\n"
                 "  nexus_eval synthesis   run the synthesis battery (F8)\n"
                 "  nexus_eval falsepos    run the false positive battery (F8)\n"
                 "  nexus_eval stability   run the stability suite (E6)\n"
                 "  nexus_eval final       run everything and write the E7 report\n"
                 "  nexus_eval all         run every battery\n"
                 "  nexus_eval interp      run the AetherLang self-check\n"
                 "  nexus_eval rules       print the AetherLang rule sheet\n";
}

int run_battery(const std::string& name,
                std::vector<nexus::evaluation::BenchmarkTask> tasks) {
    nexus::evaluation::BenchmarkRunner runner;
    const auto report = runner.run(std::move(tasks), name);
    std::cout << report.summary();
    const std::string path = "evaluation/report_" + name + ".json";
    if (nexus::evaluation::write_report(report, path)) {
        std::cout << "report written: " << path << "\n";
    } else {
        std::cout << "WARNING: could not write " << path << "\n";
    }
    return report.passed() == report.total() ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string cmd = (argc > 1) ? argv[1] : "baseline";

    if (cmd == "baseline") return run_battery("baseline", nexus::evaluation::baseline_battery());
    if (cmd == "cognition") return run_battery("cognition", nexus::evaluation::cognition_battery());
    if (cmd == "learning") return run_battery("learning", nexus::evaluation::learning_battery());
    if (cmd == "autonomy") return run_battery("autonomy", nexus::evaluation::autonomy_battery());
    if (cmd == "aetherlang") return run_battery("aetherlang", nexus::evaluation::aetherlang_battery());

    // Fase 8 — una batería por capacidad.
    if (cmd == "generalization")
        return run_battery("generalization", nexus::evaluation::generalization_battery());
    if (cmd == "code")
        return run_battery("code_comprehension",
                           nexus::evaluation::code_comprehension_battery());
    if (cmd == "architecture")
        return run_battery("architecture", nexus::evaluation::architecture_battery());
    if (cmd == "diagnosis")
        return run_battery("diagnosis", nexus::evaluation::diagnosis_battery());
    if (cmd == "planning")
        return run_battery("planning", nexus::evaluation::planning_battery());
    if (cmd == "synthesis")
        return run_battery("synthesis", nexus::evaluation::synthesis_battery());
    if (cmd == "falsepos")
        return run_battery("false_positive",
                           nexus::evaluation::false_positive_battery());
    if (cmd == "pipeline")
        return run_battery("synthesis_pipeline",
                           nexus::evaluation::synthesis_pipeline_battery());
    if (cmd == "conceptual")
        return run_battery("conceptual_synthesis",
                           nexus::evaluation::conceptual_synthesis_battery());

    if (cmd == "stability") {
        const auto report = nexus::evaluation::run_stability_suite();
        std::cout << report.summary();
        const std::string path = "evaluation/report_stability.json";
        if (nexus::evaluation::write_stability_report(report, path)) {
            std::cout << "report written: " << path << "\n";
        } else {
            std::cout << "WARNING: could not write " << path << "\n";
        }
        return 0;
    }

    if (cmd == "final") {
        const auto report = nexus::evaluation::run_final_evaluation();
        std::cout << report.summary();
        const std::string json = "evaluation/report_final.json";
        const std::string md = "evaluation/report_final.md";
        if (nexus::evaluation::write_final_report(report, json)) {
            std::cout << "report written: " << json << "\n";
        }
        if (nexus::evaluation::write_final_report(report, md)) {
            std::cout << "report written: " << md << "\n";
        }
        return 0;
    }

    if (cmd == "all") {
        int failures = 0;
        failures += run_battery("baseline", nexus::evaluation::baseline_battery());
        failures += run_battery("cognition", nexus::evaluation::cognition_battery());
        failures += run_battery("learning", nexus::evaluation::learning_battery());
        failures += run_battery("autonomy", nexus::evaluation::autonomy_battery());
        failures += run_battery("aetherlang", nexus::evaluation::aetherlang_battery());
        return failures == 0 ? 0 : 1;
    }

    if (cmd == "interp") {
        nexus::evaluation::AetherLangInterpreter interp;
        const auto r = interp.run("let x = 2 + 3 * 4\nprint x\n"
                                  "if x > 10 { print 1 } else { print 0 }\n"
                                  "let n = 0\nrepeat 3 { let n = n + 1 }\nprint n");
        if (!r.ok) {
            std::cout << "INTERP FAIL: " << r.error << "\n";
            return 1;
        }
        for (const auto& line : r.output) std::cout << line << "\n";
        return 0;
    }

    if (cmd == "rules") {
        std::cout << nexus::evaluation::AetherLangInterpreter::rule_sheet();
        return 0;
    }

    usage();
    return 2;
}
