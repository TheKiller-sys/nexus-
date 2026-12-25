#include "infrastructure/config.hpp"

#include "infrastructure/error.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace nexus {
namespace {

std::string trim(const std::string& s) {
    std::size_t b = 0;
    std::size_t e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

}  // namespace

Config Config::from_file(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        throw NotFoundError("config", "no se pudo abrir el archivo de configuración: " + path);
    }
    std::stringstream buffer;
    buffer << in.rdbuf();
    return from_string(buffer.str());
}

Config Config::from_string(const std::string& text) {
    Config cfg;
    std::istringstream stream(text);
    std::string line;
    std::string section;
    while (std::getline(stream, line)) {
        auto hash = line.find('#');
        if (hash != std::string::npos) {
            line = line.substr(0, hash);
        }
        line = trim(line);
        if (line.empty()) continue;

        if (line.front() == '[' && line.back() == ']') {
            section = trim(line.substr(1, line.size() - 2));
            continue;
        }

        auto eq = line.find('=');
        if (eq == std::string::npos) {
            throw ParseError("config", "línea de configuración inválida: " + line);
        }
        std::string key = trim(line.substr(0, eq));
        std::string value = trim(line.substr(eq + 1));
        if (!section.empty()) {
            key = section + "." + key;
        }
        cfg.set(std::move(key), std::move(value));
    }
    return cfg;
}

void Config::set(std::string key, std::string value) {
    values_[std::move(key)] = std::move(value);
}

bool Config::has(const std::string& key) const {
    return values_.find(key) != values_.end();
}

std::string Config::get_string(const std::string& key, const std::string& fallback) const {
    auto it = values_.find(key);
    return it == values_.end() ? fallback : it->second;
}

double Config::get_double(const std::string& key, double fallback) const {
    auto it = values_.find(key);
    if (it == values_.end()) return fallback;
    try {
        return std::stod(it->second);
    } catch (const std::exception&) {
        return fallback;
    }
}

int Config::get_int(const std::string& key, int fallback) const {
    auto it = values_.find(key);
    if (it == values_.end()) return fallback;
    try {
        return std::stoi(it->second);
    } catch (const std::exception&) {
        return fallback;
    }
}

bool Config::get_bool(const std::string& key, bool fallback) const {
    auto it = values_.find(key);
    if (it == values_.end()) return fallback;
    const std::string v = lower(it->second);
    if (v == "true" || v == "1" || v == "yes" || v == "on") return true;
    if (v == "false" || v == "0" || v == "no" || v == "off") return false;
    return fallback;
}

std::vector<std::string> Config::keys() const {
    std::vector<std::string> out;
    out.reserve(values_.size());
    for (const auto& [k, _] : values_) out.push_back(k);
    return out;
}

Config Config::section(const std::string& prefix) const {
    Config out;
    const std::string dotted = prefix + ".";
    for (const auto& [k, v] : values_) {
        if (k.rfind(dotted, 0) == 0) {
            out.set(k.substr(dotted.size()), v);
        }
    }
    return out;
}

Config default_config() {
    Config cfg;
    cfg.set("log.level", "info");
    cfg.set("log.capacity", "4096");

    cfg.set("atoms.max_concepts", "200000");
    cfg.set("atoms.confidence_floor", "0.05");
    cfg.set("atoms.duplicate_threshold", "0.92");
    cfg.set("atoms.contradiction_threshold", "0.75");

    cfg.set("semantic.max_tokens", "512");
    cfg.set("semantic.ambiguity_threshold", "0.6");

    cfg.set("memory.episodic_capacity", "10000");
    cfg.set("memory.working_capacity", "64");
    cfg.set("memory.decay_half_life_hours", "168");
    cfg.set("memory.forget_threshold", "0.08");

    cfg.set("reasoning.max_depth", "12");
    cfg.set("reasoning.max_inferences", "512");
    cfg.set("reasoning.prune_threshold", "0.1");

    cfg.set("prediction.horizon", "5");
    cfg.set("prediction.uncertainty_floor", "0.02");

    cfg.set("discovery.max_hypotheses", "32");
    cfg.set("discovery.novelty_threshold", "0.55");

    cfg.set("decision.risk_aversion", "0.5");
    cfg.set("decision.confidence_threshold", "0.6");

    cfg.set("synthesis.disagreement_margin", "0.15");
    cfg.set("synthesis.max_rounds", "3");

    cfg.set("evolution.consolidation_interval", "100");
    cfg.set("evolution.degradation_guard", "0.2");

    cfg.set("language.max_sentence_tokens", "40");
    cfg.set("language.uncertainty_verbosity", "normal");

    // Neural substrate (hyperdimensional vectors): dimension of the bipolar
    // vectors. 1024 gives a good similarity margin without heavy cost.
    cfg.set("neural.dim", "1024");

    // SQLite persistence.
    cfg.set("storage.sqlite_path", "data/nexus.db");

    // Web acquisition. `sources` is a comma-separated list of URLs.
    cfg.set("web.enabled", "false");
    cfg.set("web.sources", "");
    cfg.set("web.interval_minutes", "60");
    cfg.set("web.max_sentences_per_document", "40");

    return cfg;
}

}  // namespace nexus
