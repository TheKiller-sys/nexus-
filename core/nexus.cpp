#include "core/nexus.hpp"

#include "infrastructure/clock.hpp"
#include "infrastructure/log.hpp"

#include <algorithm>
#include <memory>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace nexus {

Nexus::Nexus(Config config) : config_(std::move(config)) {
    store_ = std::make_unique<AtomStore>(
        static_cast<std::size_t>(config_.get_int("atoms.max_concepts", 200000)));

    memory_ = std::make_unique<MemoryEngine>(*store_, config_);
    reasoning_ = std::make_unique<ReasoningEngine>(*store_, config_);
    semantic_ = std::make_unique<SemanticEngine>(*store_, config_);
    intuitive_ = std::make_unique<IntuitiveCore>(*store_, memory_->associative(),
                                                 memory_->semantic(), config_);
    analytical_ = std::make_unique<AnalyticalCore>(*store_, *reasoning_, config_);
    decision_ = std::make_unique<DecisionEngine>(*store_, config_);
    synthesis_ = std::make_unique<CognitiveSynthesis>(*store_, *memory_, *reasoning_, *intuitive_,
                                                      *analytical_, *decision_, config_);
    discovery_ = std::make_unique<DiscoveryEngine>(*store_, *reasoning_, config_);
    prediction_ = std::make_unique<PredictionEngine>(*store_, *reasoning_, config_);
    evolution_ = std::make_unique<CognitiveEvolution>(*store_, *memory_, config_);
    organizing_ = std::make_unique<SelfOrganizingCognition>(*store_, *synthesis_, config_);
    language_ = std::make_unique<LanguageEngine>(*store_, *semantic_, config_);

    seed_ontology();
    log_info("nexus", "NEXUS Alpha inicializado con " + std::to_string(store_->concept_count()) +
                          " conceptos base");
}

Nexus::~Nexus() = default;

void Nexus::seed_ontology() {
    // Minimal bootstrap ontology: the distinction between thing, property,
    // action and abstract. Everything else is learned.
    auto ensure = [this](const char* name, ConceptKind kind) -> ConceptId {
        const std::string canon = canonicalize(name);
        if (const Concept* existing = store_->find_by_canonical(canon)) return existing->id();
        Concept c = Concept::create(name, kind, Provenance::user("bootstrap"));
        c.set_canonical(canon);
        c.add_feature("lex:" + canon, 1.0);
        c.add_feature("kind:" + std::string(nexus::to_string(kind)), 1.0);
        c.confidence().value = 0.9;
        c.confidence().mass = 5.0;
        return store_->add(std::move(c)).id();
    };

    const ConceptId cosa = ensure("cosa", ConceptKind::Entity);
    const ConceptId entidad = ensure("entidad", ConceptKind::Entity);
    const ConceptId propiedad = ensure("propiedad", ConceptKind::Property);
    const ConceptId accion = ensure("accion", ConceptKind::Action);
    const ConceptId estado = ensure("estado", ConceptKind::State);
    const ConceptId abstracto = ensure("abstracto", ConceptKind::Abstract);
    const ConceptId animal = ensure("animal", ConceptKind::Entity);
    const ConceptId serVivo = ensure("ser vivo", ConceptKind::Entity);

    auto link = [this](ConceptId a, ConceptId b, RelationKind kind, double conf) {
        for (auto rid : store_->edges_between(a, b)) {
            const Relation* r = store_->find(rid);
            if (r && r->kind() == kind) return;
        }
        Relation r = Relation::create(a, b, kind, Provenance::user("bootstrap"));
        r.confidence() = Confidence::from_evidence(conf * 5.0, 0.0);
        store_->add(std::move(r));
    };

    link(entidad, cosa, RelationKind::IsA, 0.95);
    link(animal, serVivo, RelationKind::IsA, 0.95);
    link(serVivo, entidad, RelationKind::IsA, 0.9);
    link(propiedad, abstracto, RelationKind::IsA, 0.9);
    link(accion, abstracto, RelationKind::IsA, 0.85);
    link(estado, abstracto, RelationKind::IsA, 0.85);
    link(abstracto, cosa, RelationKind::IsA, 0.7);
}

Nexus::LearningResult Nexus::learn(const std::string& text) {
    LearningResult result;

    const SemanticFrame frame = semantic_->interpret(text);
    result.concepts = frame.entities;
    if (frame.agent) result.concepts.push_back(*frame.agent);
    if (frame.patient) result.concepts.push_back(*frame.patient);
    if (frame.predicate) result.concepts.push_back(*frame.predicate);
    result.relations = frame.relations;
    result.ambiguity = frame.ambiguity;
    result.understood = !frame.empty() && frame.ambiguity < 0.8;

    if (!result.understood) {
        result.note = "no pude interpretar la frase con suficiente claridad";
        return result;
    }

    // Encode as an episode: this is how the system remembers being told.
    memory_->encode_experience(text, result.concepts, context_.trace(), 0.6);

    // Acquire knowledge with confidence derived from interpretation quality.
    evolution_->acquire(result.concepts, std::clamp(1.0 - frame.ambiguity, 0.2, 0.95),
                        "input del usuario");

    // Reinforce the asserted relations: being told is evidence.
    for (auto rid : result.relations) {
        Relation* r = store_->find(rid);
        if (!r) continue;
        r->confidence() = r->confidence().revised_with(1.0, 0.0);
    }

    result.note = "aprendidos " + std::to_string(result.concepts.size()) + " conceptos y " +
                  std::to_string(result.relations.size()) + " relaciones";
    log_info("nexus", result.note);
    return result;
}

Response Nexus::respond(const std::string& input) {
    const std::int64_t start = now_steady_ns();
    ++turns_;

    Response response;

    // 1. Understand.
    response.frame = semantic_->interpret(input);
    language_->adapt_register(input);

    std::vector<ConceptId> seeds = response.frame.entities;
    if (response.frame.agent) seeds.push_back(*response.frame.agent);
    if (response.frame.patient) seeds.push_back(*response.frame.patient);
    if (response.frame.predicate) seeds.push_back(*response.frame.predicate);

    // Follow-up questions inherit the conversational focus.
    if (seeds.empty() || language_->refers_to_previous(response.frame)) {
        for (auto c : language_->focus()) seeds.push_back(c);
    }

    std::sort(seeds.begin(), seeds.end(),
              [](ConceptId a, ConceptId b) { return a.value() < b.value(); });
    seeds.erase(std::unique(seeds.begin(), seeds.end()), seeds.end());

    response.trace.push_back("interpretado: " + response.frame.to_string());

    // 2. Handle greetings and meta questions without a full cognitive cycle.
    if (response.frame.intent == Intent::Greeting) {
        response.text = "Hola. ¿Qué quieres que piense?";
        response.shape = ProblemShape::Unknown;
        response.elapsedMs = (now_steady_ns() - start) / 1000000;
        Turn turn;
        turn.input = input;
        turn.frame = response.frame;
        turn.output = response.text;
        language_->record_turn(std::move(turn));
        return response;
    }
    if (response.frame.intent == Intent::Meta) {
        response.text = "Soy NEXUS Alpha. Pienso con un grafo de conceptos, seis modos de "
                        "razonamiento y dos núcleos que se corrigen entre sí. Ahora mismo tengo " +
                        std::to_string(store_->concept_count()) + " conceptos y " +
                        std::to_string(store_->relation_count()) + " relaciones.";
        response.shape = ProblemShape::Unknown;
        response.elapsedMs = (now_steady_ns() - start) / 1000000;
        Turn turn;
        turn.input = input;
        turn.frame = response.frame;
        turn.output = response.text;
        language_->record_turn(std::move(turn));
        return response;
    }

    // 3. If the user asserted something, learn it first.
    bool asserted = false;
    if (response.frame.intent == Intent::Assertion || response.frame.intent == Intent::Definition) {
        const auto learned = learn(input);
        response.trace.push_back(learned.note);
        asserted = learned.understood;
    }

    // 3b. An assertion that was successfully learned is answered by confirming
    // what was stored. Running the full reasoning cycle here produces abductive
    // guesses ("quizá cosa") about a statement the user just handed us.
    if (asserted) {
        std::ostringstream ack;
        if (response.frame.intent == Intent::Definition) {
            ack << "Entendido: ";
        } else {
            ack << "Anotado: ";
        }
        auto name_of = [&](ConceptId id) -> std::string {
            const Concept* c = store_->find(id);
            return c ? c->name() : "?";
        };
        if (response.frame.agent) ack << name_of(*response.frame.agent) << " ";
        if (response.frame.predicate) ack << name_of(*response.frame.predicate) << " ";
        if (response.frame.patient) ack << name_of(*response.frame.patient);
        ack << ".";

        const std::size_t nRel = response.frame.relations.size();
        if (nRel > 0) {
            ack << " He guardado " << nRel
                << (nRel == 1 ? " relación nueva." : " relaciones nuevas.");
        }

        response.text = ack.str();
        response.thought.confidence = 0.8;
        response.shape = ProblemShape::Unknown;
        response.elapsedMs = (now_steady_ns() - start) / 1000000;
        Turn turn;
        turn.input = input;
        turn.frame = response.frame;
        turn.output = response.text;
        language_->record_turn(std::move(turn));
        log_info("nexus", "turno " + std::to_string(turns_) + " en " +
                              std::to_string(response.elapsedMs) + "ms");
        return response;
    }

    // 4. Think with the adaptive route.
    response.shape = organizing_->classify(seeds, input);
    response.thought = organizing_->solve(seeds, input, context_);
    response.trace.push_back("ruta: " + std::string(nexus::to_string(response.shape)));

    // 5. If the cycle was weak, reorganize once.
    if (response.thought.confidence < 0.25 && !response.thought.contested) {
        const auto route = organizing_->plan(response.shape);
        response.thought = organizing_->reorganize(route, response.thought, context_);
        response.trace.push_back("reorganizado tras ciclo débil");
    }

    // 6. Predict when the question asks about the future.
    if (response.frame.intent == Intent::Prediction && !seeds.empty()) {
        const auto pred = prediction_->predict(seeds, 3);
        response.trace.push_back("predicción: " + pred.statement);
    }

    // 7. Express.
    response.text = language_->express(response.thought, language_->options());
    response.elapsedMs = (now_steady_ns() - start) / 1000000;

    Turn turn;
    turn.input = input;
    turn.frame = response.frame;
    turn.thought = response.thought;
    turn.output = response.text;
    language_->record_turn(std::move(turn));

    log_info("nexus", "turno " + std::to_string(turns_) + " en " +
                          std::to_string(response.elapsedMs) + "ms");
    return response;
}

Response Nexus::query(const std::string& question) {
    return respond(question);
}

std::vector<Hypothesis> Nexus::discover(std::size_t limit) {
    return discovery_->explore(limit);
}

Prediction Nexus::predict(const std::vector<ConceptId>& variables, std::size_t horizon) {
    return prediction_->predict(variables, horizon);
}

void Nexus::evolve() {
    evolution_->evolve();
}

Nexus::HealthReport Nexus::health() const {
    HealthReport report;
    report.concepts = store_->concept_count();
    report.relations = store_->relation_count();
    report.hypotheses = store_->hypothesis_count();
    report.episodes = memory_->episodic().size();
    report.contradictions = store_->detect_contradictions().size();
    report.duplicates = store_->detect_duplicates(
        config_.get_double("atoms.duplicate_threshold", 0.92)).size();
    report.degrading = evolution_->degrading();
    report.averageConfidence = evolution_->average_confidence();

    std::ostringstream out;
    out << report.concepts << " conceptos, " << report.relations << " relaciones, "
        << report.hypotheses << " hipótesis, " << report.episodes << " episodios; "
        << report.contradictions << " contradicciones, " << report.duplicates << " duplicados; "
        << "confianza media " << static_cast<int>(report.averageConfidence * 100) << "%";
    if (report.degrading) out << "; DEGRADACIÓN DETECTADA";
    report.summary = out.str();
    return report;
}

std::string Nexus::save() const {
    std::ostringstream out;
    out << "NEXUS_STATE_V1\n";
    out << "concepts " << store_->concept_count() << "\n";
    for (auto id : store_->all_concepts()) {
        const Concept* c = store_->find(id);
        if (!c) continue;
        out << "C " << c->id().value() << "|" << c->name() << "|" << to_string(c->kind()) << "|"
            << c->canonical() << "|" << c->confidence().value << "|" << c->confidence().mass << "|";
        for (std::size_t i = 0; i < c->features().size(); ++i) {
            if (i) out << ",";
            out << c->features()[i].key << ":" << c->features()[i].weight;
        }
        out << "\n";
    }
    out << "relations " << store_->relation_count() << "\n";
    for (auto id : store_->all_relations()) {
        const Relation* r = store_->find(id);
        if (!r) continue;
        out << "R " << r->from().value() << "|" << r->to().value() << "|" << to_string(r->kind())
            << "|" << r->label() << "|" << r->weight() << "|" << r->confidence().value << "\n";
    }
    out << "MEMORY\n" << memory_->serialize();
    return out.str();
}

bool Nexus::load(const std::string& data) {
    std::istringstream in(data);
    std::string line;
    if (!std::getline(in, line) || line != "NEXUS_STATE_V1") {
        log_warn("nexus", "formato de estado desconocido");
        return false;
    }

    std::unordered_map<std::uint64_t, ConceptId> idMap;

    while (std::getline(in, line)) {
        if (line.rfind("concepts ", 0) == 0 || line.rfind("relations ", 0) == 0) continue;
        if (line == "MEMORY") break;
        if (line.empty()) continue;

        const char tag = line[0];
        if (tag == 'C') {
            std::istringstream ls(line.substr(2));
            std::string field;
            std::vector<std::string> fields;
            while (std::getline(ls, field, '|')) fields.push_back(field);
            if (fields.size() < 7) continue;

            const std::uint64_t oldId = std::stoull(fields[0]);
            const auto kind = concept_kind_from_string(fields[2]);
            Concept c = Concept::create(fields[1], kind.value_or(ConceptKind::Entity),
                                        Provenance::user("load"));
            c.set_canonical(fields[3]);
            c.confidence().value = std::stod(fields[4]);
            c.confidence().mass = std::stod(fields[5]);

            std::istringstream fs(fields[6]);
            std::string feat;
            while (std::getline(fs, feat, ',')) {
                auto colon = feat.rfind(':');
                if (colon == std::string::npos) continue;
                c.add_feature(feat.substr(0, colon), std::stod(feat.substr(colon + 1)));
            }
            Concept& stored = store_->add(std::move(c));
            idMap[oldId] = stored.id();
        } else if (tag == 'R') {
            std::istringstream ls(line.substr(2));
            std::string field;
            std::vector<std::string> fields;
            while (std::getline(ls, field, '|')) fields.push_back(field);
            if (fields.size() < 6) continue;

            auto fromIt = idMap.find(std::stoull(fields[0]));
            auto toIt = idMap.find(std::stoull(fields[1]));
            if (fromIt == idMap.end() || toIt == idMap.end()) continue;

            const auto kind = relation_kind_from_string(fields[2]);
            Relation r = Relation::create(fromIt->second, toIt->second,
                                          kind.value_or(RelationKind::Associated),
                                          Provenance::user("load"));
            r.set_label(fields[3]);
            r.set_weight(std::stod(fields[4]));
            r.confidence().value = std::stod(fields[5]);
            store_->add(std::move(r));
        }
    }

    std::string rest;
    std::stringstream buffer;
    buffer << in.rdbuf();
    rest = buffer.str();
    if (!rest.empty()) memory_->deserialize(rest);

    log_info("nexus", "estado cargado: " + std::to_string(store_->concept_count()) +
                          " conceptos, " + std::to_string(store_->relation_count()) +
                          " relaciones");
    return true;
}

}  // namespace nexus
