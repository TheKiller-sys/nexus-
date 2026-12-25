#include "domain_knowledge/cross_project.hpp"

#include <algorithm>
#include <sstream>

namespace nexus::domain {

double ReusablePattern::effective_confidence(double base_quality) const {
    const double total = static_cast<double>(successes + failures);
    // Shrinkage: sin historial, la confianza es la del patrón. Con historial,
    // converge al ratio de éxito.
    const double ratio = (static_cast<double>(successes) + 1.0) / (total + 2.0);
    const double weight = total / (total + 2.0);
    double c = base_quality * (1.0 - weight) + ratio * weight;
    if (c < 0.05) c = 0.05;
    if (c > 0.99) c = 0.99;
    return c;
}

void CrossProjectReuse::register_pattern(const CodePattern& p, const std::string& project) {
    for (auto& rp : patterns_) {
        if (rp.pattern_id == p.id) {
            if (std::find(rp.source_projects.begin(), rp.source_projects.end(), project) ==
                rp.source_projects.end()) {
                rp.source_projects.push_back(project);
            }
            return;
        }
    }
    ReusablePattern rp;
    rp.pattern_id = p.id;
    rp.source_language = p.language;
    rp.source_projects.push_back(project);
    rp.target_languages.push_back(p.language);
    patterns_.push_back(rp);
}

void CrossProjectReuse::add_projection(const std::string& pattern_id,
                                       const Projection& proj) {
    for (auto& rp : patterns_) {
        if (rp.pattern_id != pattern_id) continue;
        for (auto& existing : rp.projections) {
            if (existing.target_domain == proj.target_domain) {
                existing = proj;
                if (std::find(rp.target_languages.begin(), rp.target_languages.end(),
                              proj.target_domain) == rp.target_languages.end()) {
                    rp.target_languages.push_back(proj.target_domain);
                }
                return;
            }
        }
        rp.projections.push_back(proj);
        if (std::find(rp.target_languages.begin(), rp.target_languages.end(),
                      proj.target_domain) == rp.target_languages.end()) {
            rp.target_languages.push_back(proj.target_domain);
        }
        return;
    }
}

void CrossProjectReuse::register_use(const std::string& pattern_id, bool success) {
    for (auto& rp : patterns_) {
        if (rp.pattern_id == pattern_id) {
            ++rp.uses;
            if (success) ++rp.successes;
            else ++rp.failures;
            return;
        }
    }
}

std::vector<ReusablePattern> CrossProjectReuse::find_reusable(
    Competence competence, const std::string& target_language) const {
    (void)competence;
    std::vector<ReusablePattern> out;
    for (const auto& rp : patterns_) {
        bool has_target = std::find(rp.target_languages.begin(), rp.target_languages.end(),
                                    target_language) != rp.target_languages.end();
        if (has_target || rp.target_languages.empty()) out.push_back(rp);
    }
    // Ordenar por confianza efectiva descendente.
    std::sort(out.begin(), out.end(), [](const ReusablePattern& a, const ReusablePattern& b) {
        return a.effective_confidence(0.7) > b.effective_confidence(0.7);
    });
    return out;
}

ProjectionAudit ProjectionAuditor::audit(const Projection& p) {
    ProjectionAudit a;

    // 1. Una proyección sin diferencias y con confianza alta es sospechosa:
    //    si dos dominios fueran idénticos, no habría nada que proyectar.
    if (p.differences.empty() && p.confidence > 0.6) {
        a.weak_links.push_back("sin diferencias pero confianza " +
                               std::to_string(p.confidence));
        a.valid = false;
    }

    // 2. Slots proyectados vacíos: no hay nada que verificar.
    if (p.projected_slots.empty()) {
        a.weak_links.push_back("ningún slot proyectado");
        a.valid = false;
    }

    // 3. Racional ausente: no se puede trazar la derivación.
    if (p.rationale.empty()) {
        a.unsupported_claims.push_back("sin cadena de derivación");
        a.valid = false;
    }

    // 4. Confianza 1.0 en una proyección no verificada: imposible.
    if (p.confidence >= 1.0 && !p.verified) {
        a.unsupported_claims.push_back("confianza 1.0 sin verificación directa");
        a.valid = false;
    }

    // 5. Huecos de conocimiento declarados pero confianza alta.
    if (!p.unknown.empty() && p.confidence > 0.75) {
        a.weak_links.push_back("huecos declarados con confianza alta");
        a.valid = false;
    }

    if (a.valid) {
        a.verdict = "proyección coherente";
    } else {
        std::ostringstream os;
        os << "proyección con " << a.weak_links.size() << " eslabón(es) débil(es) y "
           << a.unsupported_claims.size() << " afirmación(es) sin respaldo";
        a.verdict = os.str();
    }
    return a;
}

}  // namespace nexus::domain
