#include "core/nexus.hpp"

#include "infrastructure/clock.hpp"
#include "infrastructure/log.hpp"
#include "storage/sqlite_store.hpp"

#include <filesystem>
#include <sstream>

namespace nexus {

// ---------------------------------------------------------------------------
// Sustrato neuronal: consultas expuestas
// ---------------------------------------------------------------------------

std::vector<neural::SimilarConcept> Nexus::neural_neighbours(ConceptId seed,
                                                             std::size_t k) const {
    return neural_->neighbours(seed, k);
}

std::optional<neural::SimilarConcept> Nexus::neural_analogy(ConceptId a, ConceptId b,
                                                            ConceptId c) const {
    return neural_->analogy(a, b, c);
}

std::optional<neural::SimilarConcept> Nexus::neural_predict(
    const std::vector<ConceptId>& context) const {
    return neural_->predict_next(context);
}

// ---------------------------------------------------------------------------
// Persistencia SQLite
// ---------------------------------------------------------------------------

namespace {

/// Collects the graph into normalized rows so the database stays queryable.
void collect_rows(const AtomStore& store,
                  std::vector<storage::ConceptRow>& concepts,
                  std::vector<storage::RelationRow>& relations,
                  std::vector<storage::RuleRow>& rules) {
    concepts.clear();
    relations.clear();
    rules.clear();

    store.for_each_concept([&](const Concept& c) {
        storage::ConceptRow row;
        row.id = c.id().value();
        row.name = c.name();
        row.canonical = c.canonical();
        row.kind = to_string(c.kind());
        row.sense = c.sense_id();
        row.confidence = c.confidence().value;
        row.mass = c.confidence().mass;
        std::ostringstream fs;
        for (std::size_t i = 0; i < c.features().size(); ++i) {
            if (i) fs << ",";
            fs << c.features()[i].key << ":" << c.features()[i].weight;
        }
        row.features = fs.str();
        concepts.push_back(std::move(row));
    });

    store.for_each_relation([&](const Relation& r) {
        storage::RelationRow row;
        row.id = r.id().value();
        row.from = r.from().value();
        row.to = r.to().value();
        row.kind = to_string(r.kind());
        row.label = r.label();
        row.weight = r.weight();
        row.confidence = r.confidence().value;
        relations.push_back(std::move(row));
    });

    store.for_each_rule([&](const Rule& r) {
        storage::RuleRow row;
        row.id = r.id().value();
        std::ostringstream as;
        for (std::size_t i = 0; i < r.antecedents().size(); ++i) {
            if (i) as << ",";
            as << r.antecedents()[i].value();
        }
        row.antecedents = as.str();
        row.consequent = r.consequent().value();
        row.support = r.support();
        row.refutations = r.refutations();
        rules.push_back(std::move(row));
    });
}

}  // namespace

bool Nexus::save_sqlite(const std::string& path, std::string* error) const {
    // SQLite cannot create the directory tree; do it here so a path like
    // data/nexus.db works on a fresh install.
    try {
        const std::filesystem::path p(path);
        if (!p.parent_path().empty()) {
            std::error_code ec;
            std::filesystem::create_directories(p.parent_path(), ec);
        }
    } catch (...) {
        // Fall through: the open below will report a precise error.
    }
    storage::SqliteStore store;
    if (!store.open(path)) {
        if (error) *error = store.error();
        return false;
    }
    if (!store.ensure_schema()) {
        if (error) *error = store.error();
        return false;
    }

    const std::string stateText = save();
    const std::string neuralText = neural_->serialize();

    std::vector<storage::ConceptRow> concepts;
    std::vector<storage::RelationRow> relations;
    std::vector<storage::RuleRow> rules;
    collect_rows(*store_, concepts, relations, rules);

    if (!store.save_state(stateText, neuralText, std::to_string(now_ms()),
                          concepts, relations, rules)) {
        if (error) *error = store.error();
        return false;
    }
    store.log_event("save_sqlite", path, now_ms());
    log_info("nexus", "SQLite: " + std::to_string(concepts.size()) + " conceptos, " +
                          std::to_string(relations.size()) + " relaciones -> " + path);
    return true;
}

bool Nexus::load_sqlite(const std::string& path, std::string* error) {
    storage::SqliteStore store;
    if (!store.open(path)) {
        if (error) *error = store.error();
        return false;
    }

    std::string stateText;
    std::string neuralText;
    if (!store.load_state(stateText, neuralText)) {
        if (error) *error = "la base no contiene estado guardado";
        return false;
    }

    // The state blob carries the substrate block too, and load() remaps its
    // ids internally. The separate neural column is a redundant copy used for
    // inspection; only fall back to it when the blob predates the NEURAL block.
    if (!load(stateText)) {
        if (error) *error = "blob de estado corrupto";
        return false;
    }
    if (!neuralText.empty() && neural_->concept_count() == 0) {
        neural_->deserialize(neuralText);
    }
    log_info("nexus", "SQLite cargado desde " + path);
    return true;
}

}  // namespace nexus
