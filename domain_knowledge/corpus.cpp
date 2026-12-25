#include "domain_knowledge/corpus.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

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

// Directorios que nunca aportan patrones útiles.
bool is_noise_dir(const std::string& name) {
    return name == "node_modules" || name == ".git" || name == ".next" ||
           name == "dist" || name == "build" || name == ".aether" ||
           name == "coverage" || name == ".turbo" || name == "out" ||
           name == ".venv" || name == "__pycache__" || name == "venv";
}

}  // namespace

bool CorpusLoader::is_code_file(const std::string& path) {
    static const char* exts[] = {".tsx", ".ts", ".jsx", ".js", ".mjs", ".cjs",
                                 ".cpp", ".cc", ".hpp", ".h",   ".py"};
    for (const char* e : exts) {
        if (has_suffix(path, e)) return true;
    }
    return false;
}

std::string CorpusLoader::language_of(const std::string& path) {
    if (has_suffix(path, ".tsx")) return "tsx";
    if (has_suffix(path, ".ts")) return "ts";
    if (has_suffix(path, ".jsx")) return "tsx";  // mismo extractor que tsx
    if (has_suffix(path, ".js") || has_suffix(path, ".mjs") || has_suffix(path, ".cjs"))
        return "js";
    if (has_suffix(path, ".cpp") || has_suffix(path, ".cc") || has_suffix(path, ".hpp") ||
        has_suffix(path, ".h"))
        return "cpp";
    if (has_suffix(path, ".py")) return "py";
    return {};
}

std::size_t CorpusLoader::load_file(const std::string& path,
                                    std::vector<CodePattern>& patterns,
                                    std::vector<ErrorPattern>& errors) const {
    const std::string language = language_of(path);
    if (language.empty()) return 0;

    const std::string source = read_text(path);
    if (source.empty()) return 0;

    PatternExtractor pe;
    auto found = pe.from_source(language, source, path);
    const std::size_t n = found.size();
    merge_into(patterns, found);

    // Diagnóstico de errores de configuración: solo tiene sentido en package.json
    // y .eslintrc, que no son código. Se leen aparte en load_project.
    (void)errors;
    return n;
}

CorpusReport CorpusLoader::load_project(const std::string& project, const std::string& root,
                                        std::vector<CodePattern>& patterns,
                                        std::vector<ErrorPattern>& errors,
                                        std::size_t maxFiles) const {
    CorpusReport report;
    report.project = project;

    std::error_code ec;
    if (!fs::exists(root, ec)) {
        report.skipped_reasons.push_back("raíz inexistente: " + root);
        return report;
    }

    // Recorrido manual para poder filtrar directorios ruidosos sin lanzar
    // excepciones en cada entrada inaccesible.
    std::vector<fs::path> stack;
    stack.push_back(fs::path(root));
    std::vector<fs::path> files;

    while (!stack.empty()) {
        fs::path dir = stack.back();
        stack.pop_back();

        fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
        if (ec) {
            report.skipped_reasons.push_back("no accesible: " + dir.string());
            ec.clear();
            continue;
        }
        for (const auto& entry : it) {
            const std::string name = entry.path().filename().string();
            if (entry.is_directory(ec)) {
                if (!is_noise_dir(name)) stack.push_back(entry.path());
            } else if (entry.is_regular_file(ec)) {
                files.push_back(entry.path());
            }
        }
    }

    std::sort(files.begin(), files.end());

    const PatternExtractor pe;
    const ErrorPatternExtractor ee;

    for (const auto& f : files) {
        if (maxFiles != 0 && report.files_scanned >= maxFiles) break;

        const std::string path = f.string();
        const std::string name = f.filename().string();

        // package.json y eslintrc alimentan el extractor de errores.
        if (name == "package.json") {
            const std::string text = read_text(path);
            if (!text.empty()) {
                auto found = ee.from_package_json(text, path);
                report.errors_found += found.size();
                merge_errors(errors, found);
            }
            continue;
        }
        if (name == ".eslintrc.json" || name == ".eslintrc") {
            const std::string text = read_text(path);
            if (!text.empty()) {
                auto found = ee.from_eslint_config(text, "", path);
                report.errors_found += found.size();
                merge_errors(errors, found);
            }
            continue;
        }

        if (!is_code_file(path)) {
            ++report.files_skipped;
            continue;
        }

        const std::string language = language_of(path);
        const std::string source = read_text(path);
        if (source.empty()) {
            ++report.files_skipped;
            report.skipped_reasons.push_back("vacío o ilegible: " + path);
            continue;
        }

        ++report.files_scanned;
        auto found = pe.from_source(language, source, path);
        report.patterns_found += found.size();
        merge_into(patterns, found);
    }

    return report;
}

void CorpusLoader::merge_into(std::vector<CodePattern>& patterns,
                              const std::vector<CodePattern>& incoming) {
    for (const auto& p : incoming) {
        const std::string sig = PatternExtractor::signature(p);
        bool merged = false;
        for (auto& existing : patterns) {
            if (PatternExtractor::signature(existing) == sig) {
                PatternExtractor::merge(existing, p);
                merged = true;
                break;
            }
        }
        if (!merged) patterns.push_back(p);
    }
}

void CorpusLoader::merge_errors(std::vector<ErrorPattern>& errors,
                                const std::vector<ErrorPattern>& incoming) {
    for (const auto& e : incoming) {
        bool merged = false;
        for (auto& existing : errors) {
            if (existing.id == e.id) {
                existing.occurrences += e.occurrences ? e.occurrences : 1;
                for (const auto& ex : e.examples) {
                    if (existing.examples.size() < 32) existing.examples.push_back(ex);
                }
                merged = true;
                break;
            }
        }
        if (!merged) {
            ErrorPattern copy = e;
            if (copy.occurrences == 0) copy.occurrences = 1;
            errors.push_back(std::move(copy));
        }
    }
}

}  // namespace nexus::domain
