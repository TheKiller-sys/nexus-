#include "domain_knowledge/corpus_ingestor.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "domain_knowledge/code_pattern.hpp"

namespace fs = std::filesystem;

namespace nexus::domain {

namespace {

std::string read_text(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::ostringstream buf;
    buf << in.rdbuf();
    return buf.str();
}

bool has_suffix(const std::string& s, const std::string& suf) {
    return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}

bool is_noise_dir(const std::string& name) {
    return name == "node_modules" || name == ".git" || name == ".next" ||
           name == "dist" || name == "build" || name == ".aether" ||
           name == "coverage" || name == ".turbo" || name == "out" ||
           name == ".venv" || name == "__pycache__" || name == "venv";
}

// Detecta si el archivo tiene un test asociado por convención de nombre.
bool has_sibling_test(const std::string& path) {
    fs::path p(path);
    std::string stem = p.stem().string();
    fs::path dir = p.parent_path();
    std::error_code ec;
    if (!fs::exists(dir, ec)) return false;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file()) continue;
        const std::string name = entry.path().filename().string();
        if (name.find(stem) != std::string::npos &&
            (name.find("test") != std::string::npos ||
             name.find("spec") != std::string::npos)) {
            return true;
        }
    }
    return false;
}

}  // namespace

std::string CorpusIngestor::language_of(const std::string& path) {
    if (has_suffix(path, ".tsx")) return "tsx";
    if (has_suffix(path, ".ts")) return "ts";
    if (has_suffix(path, ".jsx")) return "tsx";
    if (has_suffix(path, ".js") || has_suffix(path, ".mjs") || has_suffix(path, ".cjs"))
        return "js";
    if (has_suffix(path, ".cpp") || has_suffix(path, ".cc") || has_suffix(path, ".hpp") ||
        has_suffix(path, ".h"))
        return "cpp";
    if (has_suffix(path, ".py")) return "py";
    return {};
}

IngestedExample CorpusIngestor::ingest_file(const std::string& path,
                                            const std::string& source,
                                            const std::string& language) const {
    IngestedExample ex;
    ex.path = path;
    ex.language = language;

    if (language.empty()) {
        ex.quality = 0.0;
        ex.quality_reason = "lenguaje no reconocido";
        return ex;
    }
    if (source.empty()) {
        ex.quality = 0.0;
        ex.quality_reason = "archivo vacío o ilegible";
        return ex;
    }

    CodeDecomposer dec;
    ex.decomposition = dec.decompose(language, source, path);

    // Criterio de calidad: la reconstrucción es obligatoria. Si no reconstruye,
    // no se ingiere: significa que no se entendió la estructura.
    if (!ex.decomposition.reconstruction_verified) {
        ex.quality = 0.0;
        ex.quality_reason = "reconstrucción falló: " +
                            (ex.decomposition.failure_reason.empty()
                                 ? std::string("hash distinto")
                                 : ex.decomposition.failure_reason);
        return ex;
    }

    // Extraer patrones del fuente.
    PatternExtractor extractor;
    ex.patterns = extractor.from_source(language, source, path);

    // Calidad: 1.0 si tiene test hermano, 0.7 si es código válido sin test.
    if (has_sibling_test(path)) {
        ex.quality = 1.0;
        ex.quality_reason = "código con test asociado";
    } else {
        ex.quality = 0.7;
        ex.quality_reason = "código válido sin test asociado";
    }

    link_schemas(ex);
    ex.accepted = true;
    return ex;
}

IngestedExample CorpusIngestor::ingest_path(const std::string& path) const {
    const std::string lang = language_of(path);
    const std::string src = read_text(path);
    return ingest_file(path, src, lang);
}

void CorpusIngestor::link_schemas(IngestedExample& ex) {
    auto add = [&](const char* s) {
        if (std::find(ex.schemas.begin(), ex.schemas.end(), s) == ex.schemas.end()) {
            ex.schemas.emplace_back(s);
        }
    };
    for (const auto& u : ex.decomposition.units) {
        if (u.construct == "guard_clause") {
            add("control_flujo");
            add("early_return");
        } else if (u.construct == "conditional") {
            add("control_flujo");
        } else if (u.construct == "loop") {
            add("iteracion");
        } else if (u.construct == "class_definition") {
            add("abstraccion_de_datos");
        } else if (u.construct == "function_definition") {
            add("modularidad");
        } else if (u.construct == "import") {
            add("modularidad");
        } else if (u.construct == "namespace") {
            add("organizacion");
        } else if (u.construct == "type_definition") {
            add("tipado");
        }
    }
}

IngestionReport CorpusIngestor::ingest_directory(const std::string& project,
                                                 const std::string& root,
                                                 std::vector<IngestedExample>& examples,
                                                 std::vector<CodePattern>& patterns,
                                                 std::size_t maxFiles) const {
    IngestionReport rep;
    rep.project = project;

    std::error_code ec;
    if (!fs::exists(root, ec)) {
        rep.rejection_reasons.push_back("raíz inexistente: " + root);
        return rep;
    }

    std::vector<fs::path> stack;
    stack.push_back(root);

    while (!stack.empty()) {
        fs::path cur = stack.back();
        stack.pop_back();

        for (const auto& entry : fs::directory_iterator(cur, ec)) {
            if (ec) break;
            const std::string name = entry.path().filename().string();
            if (entry.is_directory(ec)) {
                if (!is_noise_dir(name)) stack.push_back(entry.path());
                continue;
            }
            if (!entry.is_regular_file(ec)) continue;
            if (maxFiles && rep.files_scanned >= maxFiles) break;

            const std::string lang = language_of(entry.path().string());
            if (lang.empty()) continue;

            ++rep.files_scanned;
            IngestedExample ex = ingest_path(entry.path().string());

            if (!ex.accepted) {
                ++rep.rejected;
                std::ostringstream os;
                os << entry.path().string() << " - " << ex.quality_reason;
                rep.rejection_reasons.push_back(os.str());
                continue;
            }

            ++rep.units_decomposed;
            if (ex.decomposition.reconstruction_verified) ++rep.reconstructions_ok;
            else ++rep.reconstructions_failed;

            if (ex.quality >= 1.0) ++rep.accepted_full;
            else if (ex.quality >= 0.7) ++rep.accepted_partial;
            else ++rep.accepted_minimal;

            rep.patterns_extracted += ex.patterns.size();

            // Fusionar patrones por firma.
            for (const auto& p : ex.patterns) {
                auto it = std::find_if(patterns.begin(), patterns.end(), [&](const CodePattern& q) {
                    return PatternExtractor::signature(q) == PatternExtractor::signature(p);
                });
                if (it == patterns.end()) {
                    patterns.push_back(p);
                } else {
                    PatternExtractor::merge(*it, p);
                }
            }

            examples.push_back(std::move(ex));
        }
    }
    return rep;
}

std::string IngestionReport::format() const {
    std::ostringstream os;
    os << "Ingesta de " << project << ":\n";
    os << "  Archivos procesados: " << files_scanned << "\n";
    os << "  Ingeridos (1.0, con test): " << accepted_full << "\n";
    os << "  Ingeridos (0.7, sin test): " << accepted_partial << "\n";
    os << "  Ingeridos (0.5, parcial):  " << accepted_minimal << "\n";
    os << "  Rechazados:                " << rejected << "\n";
    os << "  Unidades descompuestas:    " << units_decomposed << "\n";
    os << "  Reconstrucciones OK:       " << reconstructions_ok << "\n";
    os << "  Reconstrucciones fallidas: " << reconstructions_failed << "\n";
    os << "  Patrones extraídos:        " << patterns_extracted << "\n";
    if (!rejection_reasons.empty()) {
        os << "  Motivos de rechazo:\n";
        for (const auto& r : rejection_reasons) os << "    - " << r << "\n";
    }
    return os.str();
}

}  // namespace nexus::domain
