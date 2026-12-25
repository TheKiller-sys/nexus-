#include "system_model/engineering_reasoning.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace nexus {

const char* ArchitecturalFinding::kind_name() const noexcept {
    switch (kind) {
        case Kind::HighCoupling: return "high_coupling";
        case Kind::LowCohesion: return "low_cohesion";
        case Kind::Duplication: return "duplication";
        case Kind::IsolatedComponent: return "isolated_component";
        case Kind::CriticalPoint: return "critical_point";
        case Kind::Inconsistency: return "inconsistency";
        case Kind::StructuralRisk: return "structural_risk";
    }
    return "unknown";
}

std::size_t ProjectModel::total_symbols() const noexcept {
    std::size_t n = 0;
    for (const auto& f : files) n += f.symbol_count;
    return n;
}

EngineeringReasoningEngine::EngineeringReasoningEngine(Config config)
    : config_(std::move(config)) {}

// ---------------------------------------------------------------------------
// §5.1 Project model
// ---------------------------------------------------------------------------

namespace {

/// Resolves an import specifier against the set of project file paths. Returns
/// the matching path when one exists, empty otherwise. Matching is by suffix so
/// "import core" finds "src/core.py" without a full module resolver.
std::string resolve_import(const std::string& spec,
                           const std::unordered_set<std::string>& paths) {
    if (spec.empty()) return "";
    std::string normalised = spec;
    std::replace(normalised.begin(), normalised.end(), '.', '/');
    std::replace(normalised.begin(), normalised.end(), '\\', '/');
    if (!normalised.empty() && normalised.front() == '/') normalised.erase(0, 1);

    for (const auto& p : paths) {
        if (p == normalised) return p;
        if (p.size() > normalised.size() &&
            p.compare(p.size() - normalised.size(), normalised.size(), normalised) == 0) {
            return p;
        }
        // Match by basename without extension.
        auto slash = p.rfind('/');
        std::string base = slash == std::string::npos ? p : p.substr(slash + 1);
        auto dot = base.rfind('.');
        if (dot != std::string::npos) base = base.substr(0, dot);
        auto specSlash = normalised.rfind('/');
        std::string specBase = specSlash == std::string::npos
                                   ? normalised
                                   : normalised.substr(specSlash + 1);
        if (!specBase.empty() && base == specBase) return p;
    }
    return "";
}

}  // namespace

ProjectModel EngineeringReasoningEngine::build_model(
    const std::string& name,
    const std::vector<std::pair<std::string, std::string>>& files) const {
    ProjectModel model;
    model.name = name;

    std::unordered_set<std::string> paths;
    for (const auto& [path, src] : files) {
        (void)src;
        paths.insert(path);
    }

    for (const auto& [path, src] : files) {
        ProjectFile pf;
        pf.path = path;
        auto parsed = programming_.parse(src, path);
        if (parsed) {
            pf.language = parsed->language;
            pf.symbol_count = parsed->symbols.size();
            pf.dependency_count = parsed->dependencies.size();
            model.units.push_back(*parsed);
            for (const auto& dep : parsed->dependencies) {
                ProjectDependency pd;
                pd.from = path;
                pd.to = dep.to;
                pd.kind = dep.kind;
                pd.resolved = !resolve_import(dep.to, paths).empty();
                model.dependencies.push_back(std::move(pd));
            }
        }
        model.files.push_back(std::move(pf));
    }
    return model;
}

// ---------------------------------------------------------------------------
// §5.2 Architecture
// ---------------------------------------------------------------------------

double EngineeringReasoningEngine::cohesion_of(const ProjectModel& model,
                                               const std::string& file) const {
    // Cohesion = fraction of this file's symbols that share scope with another
    // symbol in the same file. A file where every function is independent is
    // a grab bag; a file where methods cluster under a class is cohesive.
    for (const auto& unit : model.units) {
        if (unit.source_name != file) continue;
        std::unordered_map<std::string, std::size_t> scopeCount;
        std::size_t total = 0;
        for (const auto& s : unit.symbols) {
            if (s.kind != SymbolKind::Function && s.kind != SymbolKind::Method &&
                s.kind != SymbolKind::Class) {
                continue;
            }
            ++scopeCount[s.scope];
            ++total;
        }
        if (total == 0) return 0.0;
        std::size_t clustered = 0;
        for (const auto& [scope, count] : scopeCount) {
            if (count > 1) clustered += count;
        }
        return static_cast<double>(clustered) / static_cast<double>(total);
    }
    return 0.0;
}

double EngineeringReasoningEngine::coupling_of(const ProjectModel& model,
                                               const std::string& file) const {
    std::unordered_set<std::string> neighbours;
    for (const auto& d : model.dependencies) {
        if (d.from == file) neighbours.insert(d.to);
        if (d.to == file) neighbours.insert(d.from);
    }
    if (model.files.empty()) return 0.0;
    return static_cast<double>(neighbours.size()) /
           static_cast<double>(std::max<std::size_t>(1, model.files.size()));
}

std::vector<ArchitecturalFinding> EngineeringReasoningEngine::analyze_architecture(
    const ProjectModel& model) const {
    std::vector<ArchitecturalFinding> out;

    // High coupling: a file with more neighbours than half the project.
    for (const auto& f : model.files) {
        const double c = coupling_of(model, f.path);
        if (c > 0.5) {
            ArchitecturalFinding af;
            af.kind = ArchitecturalFinding::Kind::HighCoupling;
            af.subject = f.path;
            af.description = "acoplamiento alto: " + std::to_string(c).substr(0, 4) +
                             " del proyecto";
            af.evidence.push_back("dependencias entrantes o salientes hacia mas de la mitad "
                                  "de los archivos");
            af.severity = std::clamp(c, 0.0, 1.0);
            out.push_back(std::move(af));
        }
    }

    // Low cohesion: a file with several top-level symbols that share no scope.
    for (const auto& f : model.files) {
        if (f.symbol_count < 3) continue;
        const double coh = cohesion_of(model, f.path);
        if (coh < 0.2) {
            ArchitecturalFinding af;
            af.kind = ArchitecturalFinding::Kind::LowCohesion;
            af.subject = f.path;
            af.description = "cohesion baja: " + std::to_string(coh).substr(0, 4);
            af.evidence.push_back("los simbolos del archivo no comparten ambito");
            af.severity = 1.0 - coh;
            out.push_back(std::move(af));
        }
    }

    // Isolated component: a file nobody imports and that imports nothing.
    for (const auto& f : model.files) {
        bool hasEdge = false;
        for (const auto& d : model.dependencies) {
            if (d.from == f.path || d.to == f.path) { hasEdge = true; break; }
        }
        if (!hasEdge && model.files.size() > 1) {
            ArchitecturalFinding af;
            af.kind = ArchitecturalFinding::Kind::IsolatedComponent;
            af.subject = f.path;
            af.description = "componente aislado: sin dependencias entrantes ni salientes";
            af.evidence.push_back("ninguna arista lo conecta con el resto del proyecto");
            af.severity = 0.4;
            out.push_back(std::move(af));
        }
    }

    // Critical point: a file that many others depend on.
    std::unordered_map<std::string, std::size_t> inDegree;
    for (const auto& d : model.dependencies) {
        if (d.resolved) ++inDegree[d.to];
    }
    for (const auto& [target, count] : inDegree) {
        if (count >= 3) {
            ArchitecturalFinding af;
            af.kind = ArchitecturalFinding::Kind::CriticalPoint;
            af.subject = target;
            af.description = "punto critico: " + std::to_string(count) +
                             " componentes dependen de el";
            af.evidence.push_back("grado de entrada " + std::to_string(count));
            af.severity = std::clamp(static_cast<double>(count) / 10.0, 0.0, 1.0);
            out.push_back(std::move(af));
        }
    }

    // Duplication: two files declaring symbols with the same name.
    std::unordered_map<std::string, std::vector<std::string>> symbolOwners;
    for (const auto& unit : model.units) {
        for (const auto& s : unit.symbols) {
            if (s.kind == SymbolKind::Function || s.kind == SymbolKind::Class) {
                symbolOwners[s.name].push_back(unit.source_name);
            }
        }
    }
    for (const auto& [name, owners] : symbolOwners) {
        if (owners.size() > 1) {
            ArchitecturalFinding af;
            af.kind = ArchitecturalFinding::Kind::Duplication;
            af.subject = name;
            af.description = "simbolo declarado en " + std::to_string(owners.size()) +
                             " archivos";
            for (const auto& o : owners) af.evidence.push_back(o);
            af.severity = 0.5;
            out.push_back(std::move(af));
        }
    }

    std::sort(out.begin(), out.end(), [](const ArchitecturalFinding& a,
                                         const ArchitecturalFinding& b) {
        return a.severity > b.severity;
    });
    return out;
}

// ---------------------------------------------------------------------------
// §5.3 Change impact
// ---------------------------------------------------------------------------

ImpactAnalysis EngineeringReasoningEngine::impact_of_change(
    const ProjectModel& model, const std::string& target) const {
    ImpactAnalysis ia;
    ia.target = target;

    // 1. What is being modified and 2. what responsibility it has.
    for (const auto& unit : model.units) {
        if (unit.source_name != target) continue;
        std::ostringstream resp;
        resp << "archivo " << target << " con " << unit.symbols.size() << " simbolos";
        ia.responsibility = resp.str();
        for (const auto& c : programming_.comprehend(unit)) {
            ia.contracts.push_back(c.name + ": " + c.responsibility);
        }
        break;
    }

    // 3. Who depends on it.
    for (const auto& d : model.dependencies) {
        if (d.to == target || d.from == target) {
            ia.dependents.push_back(d.from + " -> " + d.to);
        }
    }

    // 4. Contracts that must hold: every component in the target file.
    for (const auto& unit : model.units) {
        if (unit.source_name != target) continue;
        for (const auto& s : unit.symbols) {
            if (s.kind == SymbolKind::Function || s.kind == SymbolKind::Class) {
                ia.contracts.push_back(std::string("mantener la firma de ") + s.name);
            }
        }
    }

    // 5. Effects and 6. affected parts.
    for (const auto& dep : ia.dependents) {
        auto arrow = dep.find(" -> ");
        if (arrow == std::string::npos) continue;
        if (dep.compare(0, arrow, target) == 0) {
            ia.effects.push_back("cambia lo que consume " + dep.substr(arrow + 4));
            ia.affected.push_back(dep.substr(arrow + 4));
        } else {
            ia.effects.push_back("cambia lo que provee " + dep.substr(0, arrow));
            ia.affected.push_back(dep.substr(0, arrow));
        }
    }

    // 7. Verifications required.
    if (!ia.affected.empty()) {
        ia.verifications.push_back("compilar los componentes afectados");
        ia.verifications.push_back("ejecutar las pruebas de los dependientes");
    }
    if (ia.contracts.size() > 1) {
        ia.verifications.push_back("verificar que las firmas publicas no cambian");
    }
    if (ia.verifications.empty()) {
        ia.verifications.push_back("verificar sintaxis del archivo");
    }

    ia.confidence = ia.affected.empty() ? 0.5 : 0.75;
    return ia;
}

// ---------------------------------------------------------------------------
// §5.4 Causal diagnosis
// ---------------------------------------------------------------------------

Diagnosis EngineeringReasoningEngine::diagnose(const std::string& symptom,
                                               const ProjectModel* model) const {
    Diagnosis d;
    d.symptom = symptom;

    // Candidate causes come from two sources: unresolved dependencies in the
    // project model and structural findings that match the symptom text.
    if (model) {
        for (const auto& dep : model->dependencies) {
            if (!dep.resolved) {
                CausalHypothesis h;
                h.cause = "dependencia no resuelta: " + dep.to;
                h.evidence.push_back(dep.from + " importa " + dep.to +
                                     " pero no existe en el proyecto");
                h.confidence = 0.6;
                d.hypotheses.push_back(std::move(h));
            }
        }
        for (const auto& f : analyze_architecture(*model)) {
            CausalHypothesis h;
            h.cause = std::string(f.kind_name()) + " en " + f.subject;
            h.evidence = f.evidence;
            h.confidence = f.severity * 0.7;
            d.hypotheses.push_back(std::move(h));
        }
    }

    // A hypothesis whose evidence is empty is discarded, not silently kept.
    for (auto& h : d.hypotheses) {
        if (h.evidence.empty()) {
            h.discarded = true;
            h.discard_reason = "sin evidencia asociada";
        }
    }

    // Most likely: highest confidence among non-discarded.
    double best = 0.0;
    for (const auto& h : d.hypotheses) {
        if (!h.discarded && h.confidence > best) {
            best = h.confidence;
            d.most_likely = h.cause;
        }
    }

    if (!d.hypotheses.empty()) {
        d.required_tests.push_back("reproducir el sintoma de forma aislada");
        d.required_tests.push_back("verificar cada causa candidata por separado");
    }
    return d;
}

// ---------------------------------------------------------------------------
// §5.5 Technical planning
// ---------------------------------------------------------------------------

TechnicalPlan EngineeringReasoningEngine::plan(
    const std::string& goal, const std::vector<std::string>& subgoals) const {
    TechnicalPlan p;
    p.goal = goal;

    // Each subgoal becomes a step. The first step has no dependency; each
    // subsequent step depends on all previous ones, which is the conservative
    // ordering: nothing later can start before everything earlier is done.
    for (std::size_t i = 0; i < subgoals.size(); ++i) {
        PlanStep step;
        step.objective = subgoals[i];
        for (std::size_t j = 0; j < i; ++j) {
            step.depends_on.push_back(subgoals[j]);
        }
        step.acceptance.push_back("el objetivo '" + subgoals[i] + "' queda demostrado");
        step.verifications.push_back("prueba reproducible de '" + subgoals[i] + "'");
        if (i > 0) {
            step.risks.push_back("depende de " + std::to_string(i) + " pasos previos");
        }
        p.steps.push_back(std::move(step));
    }

    p.coherent = validate_plan(p);
    p.coherence_note = p.coherent ? "orden valido: ninguna dependencia apunta hacia atras"
                                  : "plan incoherente: hay dependencias no satisfechas";
    return p;
}

bool EngineeringReasoningEngine::validate_plan(const TechnicalPlan& plan) const {
    std::unordered_map<std::string, std::size_t> index;
    for (std::size_t i = 0; i < plan.steps.size(); ++i) {
        index[plan.steps[i].objective] = i;
    }
    for (std::size_t i = 0; i < plan.steps.size(); ++i) {
        for (const auto& dep : plan.steps[i].depends_on) {
            auto it = index.find(dep);
            if (it == index.end()) return false;   // names a step that does not exist
            if (it->second >= i) return false;     // depends on itself or a later step
        }
    }
    return true;
}

}  // namespace nexus
