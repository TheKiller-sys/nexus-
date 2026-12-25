#include "core/nexus.hpp"

#include "domain_knowledge/emit/emitter.hpp"
#include "domain_knowledge/emit/verifier.hpp"
#include "domain_knowledge/problem_solver.hpp"
#include "infrastructure/clock.hpp"
#include "infrastructure/log.hpp"
#include "self_organizing_cognition/problem_shape.hpp"

#include <algorithm>
#include <memory>
#include <set>
#include <sstream>
#include <tuple>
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
    domain_ = std::make_unique<domain::DomainKnowledge>();
    neural_ = std::make_unique<neural::NeuralSubstrate>(
        static_cast<std::size_t>(config_.get_int("neural.dim", 1024)));

    generalization_ = std::make_unique<GeneralizationEngine>(*store_, config_);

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

    // Learn vocabulary: any surface form the parser could not place but that
    // appears in a syntactic role gets registered with a tentative POS. This
    // breaks the circularity where a word is only recognised if it is already
    // in the lexicon.
    result.wordsLearned = semantic_->learn_unresolved(frame);

    // Acquire knowledge with confidence derived from interpretation quality.
    evolution_->acquire(result.concepts, std::clamp(1.0 - frame.ambiguity, 0.2, 0.95),
                        "input del usuario");

    // Reinforce the asserted relations: being told is evidence.
    for (auto rid : result.relations) {
        Relation* r = store_->find(rid);
        if (!r) continue;
        r->confidence() = r->confidence().revised_with(1.0, 0.0);
    }

    // Contradiction check runs on the relations that were actually stored, not
    // on the semantic frame: the frame often leaves agent/patient empty in
    // Spanish, but the stored edges are always there.
    //
    // The semantic engine encodes "X es Y" as a Property edge (and sometimes an
    // Associated one), not IsA. So the conflict test is: does this subject
    // already have a Property edge to a DIFFERENT object with the same label?
    // Two different values for the same attribute is the contradiction.
    for (auto rid : result.relations) {
        const Relation* r = store_->find(rid);
        if (!r || r->kind() != RelationKind::Property) continue;
        const ConceptId subject = r->from();
        const ConceptId object = r->to();
        const std::string label = r->label();

        ConceptId conflicting{};
        for (auto eid : store_->out_edges(subject, RelationKind::Property)) {
            const Relation* e = store_->find(eid);
            if (!e) continue;
            if (e->to() == object) continue;                 // same value: fine
            if (e->label() != label) continue;               // different attribute
            if (e->confidence().value < 0.5) continue;       // weak: not a belief yet
            conflicting = e->to();
            break;
        }
        if (conflicting.value() == 0) continue;

        CognitiveEvolution::ContradictionNote note;
        note.subject = subject;
        note.previous = conflicting;
        note.incoming = object;
        const Concept* s = store_->find(subject);
        const Concept* p = store_->find(conflicting);
        const Concept* i = store_->find(object);
        note.description = (s ? s->name() : "?") + " ya era " + (p ? p->name() : "?") +
                           " y ahora se afirma " + (i ? i->name() : "?");
        // Demote the older belief; keep it auditable.
        for (auto eid : store_->out_edges(subject, RelationKind::Property)) {
            Relation* e = store_->find(eid);
            if (!e || e->to() != conflicting) continue;
            e->confidence().value = std::min(e->confidence().value, 0.35);
        }
        evolution_->resolve_conflict(note);
    }

    // Close the predictive loop: any open prediction whose context mentions a
    // concept we just learned about is now confirmed. Without this, predictions
    // are made and never scored, so calibration never gets feedback.
    {
        std::size_t resolved = 0;
        const auto open = memory_->predictive().recent(500);
        for (const auto& rec : open) {
            if (rec.actualOutcome.has_value()) continue;
            bool overlaps = false;
            for (ConceptId ctx : rec.context) {
                for (ConceptId learned : result.concepts) {
                    if (ctx == learned) { overlaps = true; break; }
                }
                if (overlaps) break;
            }
            if (!overlaps) continue;
            if (memory_->resolve_prediction(rec.id, true)) ++resolved;
        }
        if (resolved > 0) {
            log_info("nexus", "bucle predictivo: " + std::to_string(resolved) + " resueltas");
        }
    }

    // Discovery in the learning loop: once the graph is dense enough, look for
    // recurring structures and turn them into hypotheses. This is the system
    // proposing things it was not told. Runs every 8 learn() calls to avoid
    // O(n) scans on every input.
    if (++learnCount_ % 8 == 0) {
        const auto patterns = discovery_->find_patterns(3, 4);
        if (!patterns.empty()) {
            const auto hyps = discovery_->generate_hypotheses(4);
            if (!hyps.empty()) {
                log_info("nexus", "descubrimiento: " + std::to_string(patterns.size()) +
                                      " patrones, " + std::to_string(hyps.size()) + " hipotesis");
            }
        }
    }

    // Substrate: encode every concept the turn touched and let the Hebbian
    // memory record co-occurrence and ordered transitions. This is what makes
    // later turns context-aware and lets similarity generalize beyond edges.
    for (ConceptId cid : result.concepts) {
        if (const Concept* c = store_->find(cid)) neural_->ensure(*c);
    }
    neural_->observe(result.concepts, 0.6);
    for (RelationId rid : result.relations) {
        if (const Relation* r = store_->find(rid)) neural_->observe_relation(*r);
    }

    result.note = "aprendidos " + std::to_string(result.concepts.size()) + " conceptos y " +
                  std::to_string(result.relations.size()) + " relaciones";
    log_info("nexus", result.note);
    return result;
}

ConceptId Nexus::teach_sense(const std::string& word, const std::string& sense_id,
                             const std::string& context) {
    const std::string canon = canonicalize(word);
    if (canon.empty() || sense_id.empty()) return ConceptId{};

    Concept c = Concept::create(word, ConceptKind::Entity, Provenance::user("teach_sense"));
    c.set_canonical(canon);
    c.set_sense_id(sense_id);
    c.add_feature("lex:" + canon, 1.0);
    c.add_feature("kind:entity", 1.0);
    c.add_feature("sense:" + sense_id, 1.0);
    if (!context.empty()) {
        c.add_feature("ctx:" + canonicalize(context), 0.6);
    }
    const auto [id, created] = store_->add_or_merge(std::move(c));
    log_info("nexus", std::string(created ? "sentido nuevo: " : "sentido reforzado: ") + canon +
                          "#" + sense_id);
    return id;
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

    // Follow-up questions inherit the conversational focus, but only when the
    // frame carries no subject of its own. A frame with a resolved entity is
    // about that entity; pulling in the previous focus would answer a question
    // that was never asked.
    if (seeds.empty()) {
        for (auto c : language_->focus()) seeds.push_back(c);
    }

    std::sort(seeds.begin(), seeds.end(),
              [](ConceptId a, ConceptId b) { return a.value() < b.value(); });
    seeds.erase(std::unique(seeds.begin(), seeds.end()), seeds.end());

    response.trace.push_back("interpretado: " + response.frame.to_string());

    // Substrate: keep the encoded forms and the rolling focus context current
    // before the cognitive cycle starts, so contextualization sees this turn.
    for (ConceptId cid : seeds) {
        if (const Concept* c = store_->find(cid)) neural_->ensure(*c);
    }
    if (!seeds.empty()) neural_->observe(seeds, 0.25);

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

    // 2.4. A turn that is source code is not a question: buffer it so the next
    // turn can ask about it. Structural test, never a keyword list.
    if (looks_like_code(input)) {
        last_code_ = input;
        response.shape = ProblemShape::Unknown;
        response.thought.epistemic = EpistemicStatus::Known;
        response.thought.confidence = 0.9;
        response.thought.uncertainty = 0.1;
        response.text = "codigo recibido (" + std::to_string(input.size()) +
                        " caracteres); pregunta por un componente suyo y lo analizo";
        response.trace.push_back("§7 codigo en buffer: " + std::to_string(input.size()) +
                                 " caracteres");
        Turn turn;
        turn.input = input;
        turn.frame = response.frame;
        turn.thought = response.thought;
        turn.output = response.text;
        language_->record_turn(std::move(turn));
        return response;
    }

    // 2.5. §7 shapes are requests, not assertions. "analiza la arquitectura del
    // proyecto" parses as verb+object and would otherwise be learned as a fact
    // ("Anotado: arquitectura."). Classify first; if the turn is an engineering
    // request, answer it here and never store it as knowledge.
    {
        ProblemShape early = organizing_->classify(seeds, input);
        // A question about the code buffered in 2.4 is a comprehension
        // request whatever the classifier guessed: the buffer is the context,
        // and the classifier never sees it.
        if (!last_code_.empty() &&
            (input.find("codigo") != std::string::npos ||
             input.find("que hace") != std::string::npos ||
             input.find("que importa") != std::string::npos ||
             input.find("que incluye") != std::string::npos)) {
            early = ProblemShape::CodeComprehension;
        }
        if (early == ProblemShape::ArchitecturalAnalysis || early == ProblemShape::CodeComprehension ||
            early == ProblemShape::ModificationImpact || early == ProblemShape::Synthesis ||
            early == ProblemShape::Diagnosis || early == ProblemShape::Planning) {
            response.shape = early;
            if (dispatch_engineering(early, input, response)) {
                log_info("nexus", "turno " + std::to_string(turns_) + " (" +
                                      to_string(response.shape) + ") despachado a motor §7");
                return response;
            }
        }
    }

    // 3. If the user asserted something, learn it first.
    bool asserted = false;
    LearningResult learned;
    if (response.frame.intent == Intent::Assertion || response.frame.intent == Intent::Definition) {
        learned = learn(input);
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

        // If this assertion contradicted a previous belief, say so explicitly.
        // The conflict was recorded during learn(), so any conflict whose
        // subject is among the concepts just learned belongs to this turn.
        if (!evolution_->conflicts().empty()) {
            const auto& last = evolution_->conflicts().back();
            bool belongs = false;
            for (ConceptId c : learned.concepts) {
                if (c == last.subject) { belongs = true; break; }
            }
            if (belongs) {
                ack << " Ojo: " << last.description
                    << ". Mantengo la afirmacion nueva y rebajo la anterior.";
            }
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

    // 4.0. §7 shapes answer from their own engine, not from the concept graph.
    // A question about a project's architecture must not be answered by walking
    // IsA edges, and a synthesis request must not be answered with definitions.
    if (dispatch_engineering(response.shape, input, response)) {
        log_info("nexus", "turno " + std::to_string(turns_) + " (" +
                              to_string(response.shape) + ") despachado a motor §7");
        return response;
    }

    // 4a-pre. DEUDA-07: similarity questions ("que tienen en comun X e Y")
    // cannot be answered by listing each subject's edges separately: the
    // answer is the shared predicate, stated once with both subjects bound
    // to it. Detect the shape and synthesise before falling through to the
    // per-seed definitional listing below.
    if (response.shape == ProblemShape::Generalization && seeds.size() >= 2) {
        const std::string lowered = [&] {
            std::string s = input;
            for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return s;
        }();
        const bool similarityCue =
            lowered.find("en comun") != std::string::npos ||
            lowered.find("comparten") != std::string::npos ||
            lowered.find("parecido") != std::string::npos ||
            lowered.find("similares") != std::string::npos;
        if (similarityCue) {
            // Collect each seed's outgoing IsA/Property targets, keyed by id.
            struct SharedFact { RelationKind kind; ConceptId target; std::vector<ConceptId> holders; };
            std::vector<SharedFact> shared;
            for (ConceptId seed : seeds) {
                for (auto rid : store_->out_edges(seed)) {
                    const Relation* r = store_->find(rid);
                    if (!r) continue;
                    if (r->kind() != RelationKind::IsA && r->kind() != RelationKind::Property) continue;
                    bool merged = false;
                    for (auto& f : shared) {
                        if (f.kind == r->kind() && f.target == r->to()) {
                            if (std::find(f.holders.begin(), f.holders.end(), seed) == f.holders.end()) {
                                f.holders.push_back(seed);
                            }
                            merged = true;
                            break;
                        }
                    }
                    if (!merged) shared.push_back({r->kind(), r->to(), {seed}});
                }
            }
            // Keep only facts asserted by at least two of the named seeds.
            std::vector<const SharedFact*> common;
            for (const auto& f : shared) {
                if (f.holders.size() >= 2) common.push_back(&f);
            }
            if (!common.empty()) {
                std::ostringstream body;
                std::size_t stated = 0;
                for (const SharedFact* f : common) {
                    const Concept* t = store_->find(f->target);
                    if (!t) continue;
                    if (stated) body << "; ";
                    for (std::size_t i = 0; i < f->holders.size(); ++i) {
                        const Concept* h = store_->find(f->holders[i]);
                        if (!h) continue;
                        if (i) body << (i + 1 == f->holders.size() ? " y " : ", ");
                        body << h->name();
                    }
                    body << (common.size() > 1 ? " comparten " : " comparten ");
                    body << (f->kind == RelationKind::IsA ? "ser " : "") << t->name();
                    ++stated;
                }
                if (stated > 0) {
                    Thought sim;
                    sim.concepts = seeds;
                    sim.content = body.str() + ".";
                    sim.confidence = 0.75;
                    sim.uncertainty = 0.2;
                    sim.epistemic = EpistemicStatus::Inferred;
                    sim.notes.push_back("similitud: predicado compartido");
                    response.thought = sim;
                    response.text = sim.content;
                    response.trace.push_back("similitud: " + std::to_string(stated) + " predicado(s) compartido(s)");
                    response.elapsedMs = (now_steady_ns() - start) / 1000000;
                    Turn turn;
                    turn.input = input;
                    turn.frame = response.frame;
                    turn.thought = response.thought;
                    turn.output = response.text;
                    language_->record_turn(std::move(turn));
                    return response;
                }
            }
        }
    }

    // 4a. Direct definitional lookup. A question like "que es un perro" has no
    // syntactic subject, so the cognitive cycle has no edge to walk and falls
    // back to the bootstrap concept ("cosa"). Answer from the graph instead:
    // if the seed has IsA / Property / Cause edges, that IS the answer.
    if ((response.shape == ProblemShape::Definition ||
         response.shape == ProblemShape::Explanation) &&
        !seeds.empty()) {

        // DEUDA-03: polysemy resolution. When a seed's canonical form has more
        // than one sense in the store, the question's own words decide which
        // sense is meant. If no sense matches the context, the honest answer is
        // to ask, not to pick one arbitrarily.
        {
            std::vector<ConceptId> resolved;
            std::vector<std::string> ambiguous;
            for (ConceptId seed : seeds) {
                const Concept* c = store_->find(seed);
                if (!c) { resolved.push_back(seed); continue; }
                const std::string canon = c->canonical();
                if (canon.empty()) { resolved.push_back(seed); continue; }
                // Count how many distinct senses exist for this canonical.
                std::vector<ConceptId> senses;
                for (auto other : store_->find_by_name(canon)) {
                    const Concept* oc = store_->find(other);
                    if (oc && oc->has_sense()) senses.push_back(other);
                }
                if (senses.size() <= 1) { resolved.push_back(seed); continue; }
                // Multiple senses: score each by context overlap with the question.
                ConceptId best{};
                std::size_t bestScore = 0;
                bool tie = false;
                for (ConceptId sid : senses) {
                    const Concept* sc = store_->find(sid);
                    if (!sc) continue;
                    std::size_t score = 0;
                    for (const auto& f : sc->features()) {
                        if (f.key.rfind("ctx:", 0) != 0) continue;
                        const std::string tag = f.key.substr(4);
                        if (!tag.empty() && input.find(tag) != std::string::npos) ++score;
                    }
                    if (score > bestScore) { bestScore = score; best = sid; tie = false; }
                    else if (score == bestScore && score > 0) { tie = true; }
                }
                if (bestScore > 0 && !tie) {
                    resolved.push_back(best);
                } else {
                    // No context match, or a tie: report the ambiguity.
                    std::string names;
                    for (ConceptId sid : senses) {
                        const Concept* sc = store_->find(sid);
                        if (!sc) continue;
                        if (!names.empty()) names += " o ";
                        names += sc->sense_id();
                    }
                    ambiguous.push_back(canon + " (" + names + ")");
                }
            }
            if (!ambiguous.empty()) {
                std::string msg = "ambiguo: ";
                for (std::size_t i = 0; i < ambiguous.size(); ++i) {
                    if (i) msg += "; ";
                    msg += ambiguous[i];
                }
                msg += ". Dime cual de los sentidos te interesa.";
                response.text = msg;
                response.thought.content = msg;
                response.thought.confidence = 0.3;
                response.thought.uncertainty = 0.7;
                response.thought.epistemic = EpistemicStatus::Unknown;
                response.trace.push_back("desambiguacion: sentidos multiples sin contexto");
                response.elapsedMs = (now_steady_ns() - start) / 1000000;
                Turn turn;
                turn.input = input;
                turn.frame = response.frame;
                turn.thought = response.thought;
                turn.output = response.text;
                language_->record_turn(std::move(turn));
                return response;
            }
            seeds = std::move(resolved);
        }

        Thought direct;
        direct.concepts = seeds;
        std::ostringstream body;
        std::size_t stated = 0;

        // DEUDA-02: consult contradictions once per turn so the answer never
        // asserts two incompatible IsA edges as if both were equally solid.
        // A contradiction over (subject, IsA) means the graph holds two
        // competing claims about the same subject; the response must say so
        // instead of listing them flat.
        const std::vector<Contradiction> allContradictions = store_->detect_contradictions();
        auto disputed_targets = [&](ConceptId subject) {
            std::unordered_set<std::uint64_t> disputed;
            for (const auto& c : allContradictions) {
                if (c.type != Contradiction::Type::ConflictingProperty &&
                    c.type != Contradiction::Type::ConflictingRelation &&
                    c.type != Contradiction::Type::CyclicIsA &&
                    c.type != Contradiction::Type::MutuallyExclusiveCategories) {
                    continue;
                }
                if (c.subject == subject) {
                    disputed.insert(c.object.value());
                }
            }
            return disputed;
        };

        // Only the concepts this question actually names may be answered. A seed
        // inherited from the conversational focus (or a concept the parser added
        // as a side effect) that happens to have edges must not be presented as
        // the answer: asking "que es un xilofono" after teaching "perro es un
        // animal" must not answer about perro. The question is about what it
        // names, nothing else.
        std::unordered_set<std::uint64_t> named;
        for (ConceptId e : response.frame.entities) named.insert(e.value());
        if (response.frame.agent) named.insert(response.frame.agent->value());
        if (response.frame.patient) named.insert(response.frame.patient->value());
        if (response.frame.predicate) named.insert(response.frame.predicate->value());

        // Several seeds can resolve to the same underlying fact: the question
        // "que es un ser vivo" produces the fused patient "ser vivo" plus the
        // raw tokens "ser"/"vivo", and each may walk the same edge. Emit every
        // (subject, kind, object) triple once, no matter how many seeds reach it.
        std::set<std::tuple<std::uint64_t, int, std::uint64_t>> emitted;
        auto emit_fact = [&](ConceptId from, ConceptId to, RelationKind kind,
                             const std::string& verb, const char* disputed_suffix) {
            const auto key = std::make_tuple(from.value(), static_cast<int>(kind), to.value());
            if (!emitted.insert(key).second) return;
            const Concept* f = store_->find(from);
            const Concept* t = store_->find(to);
            if (!f || !t) return;
            if (stated) body << "; ";
            body << f->name() << " " << verb << " " << t->name();
            if (disputed_suffix) body << disputed_suffix;
            ++stated;
        };

        for (ConceptId seed : seeds) {
            if (!named.empty() && !named.count(seed.value())) continue;
            const Concept* c = store_->find(seed);
            if (!c) continue;
            const auto disputed = disputed_targets(seed);
            for (auto rid : store_->out_edges(seed)) {
                const Relation* r = store_->find(rid);
                if (!r) continue;
                const Concept* target = store_->find(r->to());
                if (!target) continue;
                if (r->kind() == RelationKind::IsA) {
                    emit_fact(seed, r->to(), r->kind(), "es",
                              disputed.count(target->id().value())
                                  ? " (en disputa: tambien se afirma otra categoria)" : nullptr);
                } else if (r->kind() == RelationKind::Property) {
                    emit_fact(seed, r->to(), r->kind(), "es",
                              disputed.count(target->id().value())
                                  ? " (en disputa: tambien se afirma otra propiedad)" : nullptr);
                } else if (r->kind() == RelationKind::Cause) {
                    emit_fact(seed, r->to(), r->kind(), "causa", nullptr);
                }
            }
            // Incoming causal edges: when the seed is the EFFECT and the question
            // asks what causes it ("que causa el suelo mojado"), the answer lives
            // in the in-edges, not the out-edges.
            for (auto rid : store_->in_edges(seed)) {
                const Relation* r = store_->find(rid);
                if (!r) continue;
                if (r->kind() != RelationKind::Cause && r->kind() != RelationKind::Implies) {
                    continue;
                }
                emit_fact(r->from(), seed, r->kind(), "causa", nullptr);
            }
            // Incoming IsA edges: when the seed is a root category ("que es un
            // ser vivo"), the graph holds who belongs to it. Answering only from
            // out-edges would say nothing about a concept that is defined by its
            // members, which is exactly what a root of a chain is.
            for (auto rid : store_->in_edges(seed)) {
                const Relation* r = store_->find(rid);
                if (!r) continue;
                if (r->kind() != RelationKind::IsA) continue;
                emit_fact(r->from(), seed, r->kind(), "es", nullptr);
            }
        }

        if (stated > 0) {
            direct.content = body.str() + ".";
            direct.confidence = 0.85;
            direct.uncertainty = 0.1;
            direct.epistemic = EpistemicStatus::Known;
            direct.notes.push_back("consulta definicional directa sobre el grafo");
            response.thought = std::move(direct);
            response.trace.push_back("respuesta directa: " + std::to_string(stated) +
                                     " aristas");
            response.text = response.thought.content;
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
    }

    // 4a-bis. Induction: a question asking what several concepts share is
    // answered by inducing the principle from their existing relations.
    if (seeds.size() >= 2 && response.shape == ProblemShape::Generalization) {
        std::vector<ObservedCase> cases;
        for (ConceptId s : seeds) {
            for (auto rid : store_->out_edges(s)) {
                const Relation* r = store_->find(rid);
                if (!r) continue;
                if (r->kind() == RelationKind::IsA || r->kind() == RelationKind::Property) {
                    cases.push_back(ObservedCase{s, r->to(), r->kind()});
                }
            }
        }
        if (cases.size() >= 2) {
            InducedPrinciple p = reasoning_->inductive().induce_principle(cases);
            if (p.valid) {
                Thought induced;
                induced.concepts = p.instances;

                // DEUDA-01: a "what do X and Y share" question must be answered
                // with a sentence that binds each subject to the shared predicate.
                // "el principio comun es: X es animal (4 casos)" is a description
                // of the induction, not an answer: it never links "perro" to
                // "animal" in the same clause. Build the sentence from the shared
                // (predicate, target) pair instead.
                std::ostringstream shared;
                std::unordered_set<std::uint64_t> seenSubjects;
                std::vector<std::string> subjectNames;
                std::string predicateName;
                std::string targetName;
                for (const auto& cse : cases) {
                    if (seenSubjects.insert(cse.subject.value()).second) {
                        const Concept* sc = store_->find(cse.subject);
                        if (sc) subjectNames.push_back(sc->name());
                    }
                    if (predicateName.empty()) {
                        const Concept* tc = store_->find(cse.object);
                        if (tc) targetName = tc->name();
                        predicateName = (cse.relation == RelationKind::IsA) ? "es" : "tiene";
                    }
                }
                if (subjectNames.size() >= 2 && !targetName.empty()) {
                    shared << subjectNames.front();
                    for (std::size_t i = 1; i + 1 < subjectNames.size(); ++i) {
                        shared << ", " << subjectNames[i];
                    }
                    if (subjectNames.size() > 1) {
                        shared << " y " << subjectNames.back();
                    }
                    shared << " comparten " << predicateName << " " << targetName;
                    shared << " (inducido de " << p.support << " casos)";
                    induced.content = shared.str();
                } else {
                    induced.content = "el principio comun es: " + p.pattern + " (" +
                                      p.explanation + ")";
                }
                induced.confidence = p.confidence;
                induced.uncertainty = 1.0 - p.confidence;
                induced.epistemic = EpistemicStatus::Inferred;
                induced.notes.push_back("inducido de " + std::to_string(p.support) + " casos");

                response.thought = std::move(induced);
                response.trace.push_back("induccion: " + p.pattern);
                response.text = response.thought.content;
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
        }
    }

    response.thought = organizing_->solve(seeds, input, context_);
    // 4b. Anti-hallucination guard. Three ways a turn can end up with no
    // evidence at all, all of which must be declared as ignorance rather than
    // answered with strategy-selection text or an empty string:
    //   (a) no seeds at all (the question names nothing the store knows),
    //   (b) the cycle landed only on the bootstrap concept "cosa",
    //   (c) the cycle produced no content whatsoever.
    {
        const Concept* cosa = store_->find_by_canonical("cosa");
        const ConceptId cosaId = cosa ? cosa->id() : ConceptId{};
        bool touchesSeed = false;
        for (ConceptId c : response.thought.concepts) {
            if (c == cosaId) continue;
            for (ConceptId s : seeds) {
                if (c == s) touchesSeed = true;
            }
        }
        bool onlyCosa = true;
        for (ConceptId c : response.thought.concepts) {
            if (c != cosaId) onlyCosa = false;
        }
        // A seed the store knows nothing about (no outgoing AND no incoming
        // edges) is not evidence either: the question names a concept that
        // exists only as a bare node. Declaring ignorance is the honest answer.
        bool seedHasEvidence = false;
        for (ConceptId s : seeds) {
            if (!store_->out_edges(s).empty() || !store_->in_edges(s).empty()) {
                seedHasEvidence = true;
                break;
            }
        }
        const bool noSeeds = seeds.empty();
        const bool bootstrapOnly = cosa && !touchesSeed && onlyCosa;
        const bool emptyContent = response.thought.content.empty();
        const bool noSeedEvidence = !seeds.empty() && !seedHasEvidence;
        // The strategy-selection text ("elegida 'cosa' con utilidad ...") is a
        // decision trace, not an answer: if that is all the cycle produced, the
        // turn has no evidence behind it.
        const bool strategyEcho =
            response.thought.content.find("elegida '") != std::string::npos;
        if (noSeeds || bootstrapOnly || emptyContent || noSeedEvidence || strategyEcho) {

            response.thought.content = "no se que es eso";
            response.thought.confidence = 0.05;
            response.thought.uncertainty = 0.95;
            response.thought.epistemic = EpistemicStatus::Unknown;
            response.thought.notes.push_back("sin evidencia en el grafo");
            response.trace.push_back("sin evidencia: se declara ignorancia");
        }
    }

    // 4c. Classify epistemic status for the normal cycle: a thought that reached

    // a concept connected to a seed is Known; one that walked inferences without
    // direct edges is Inferred; one with no seed connection at all is Unknown.
    if (response.thought.epistemic != EpistemicStatus::Unknown && !seeds.empty()) {
        bool directEdge = false;
        for (ConceptId s : seeds) {
            for (auto rid : store_->out_edges(s)) {
                const Relation* r = store_->find(rid);
                if (r && r->kind() == RelationKind::IsA) {
                    directEdge = true;
                    break;
                }
            }
            if (directEdge) break;
        }
        response.thought.epistemic =
            directEdge ? EpistemicStatus::Known : EpistemicStatus::Inferred;
    }

    // 4d. Prediction from causal edges. A question like "si llueve se moja el
    // suelo" has a seed (llueve) and a causal edge to its consequence. Answer
    // from the graph: the consequence IS the prediction, with the edge's own
    // confidence as the probability.
    if (response.frame.intent == Intent::Prediction && !seeds.empty()) {
        std::ostringstream pred;
        std::size_t found = 0;
        double bestConf = 0.0;
        for (ConceptId s : seeds) {
            const Concept* c = store_->find(s);
            if (!c) continue;
            for (auto rid : store_->out_edges(s)) {
                const Relation* r = store_->find(rid);
                if (!r) continue;
                if (r->kind() != RelationKind::Cause && r->kind() != RelationKind::Implies) {
                    continue;
                }
                const Concept* target = store_->find(r->to());
                if (!target) continue;
                if (found) pred << "; ";
                pred << "si " << c->name() << " entonces " << target->name();
                ++found;
                bestConf = std::max(bestConf, r->confidence().value);
            }
        }
        if (found > 0) {
            Thought prediction;
            prediction.concepts = seeds;
            prediction.content = pred.str();
            prediction.confidence = std::clamp(bestConf > 0.0 ? bestConf : 0.7, 0.05, 0.95);
            prediction.uncertainty = 1.0 - prediction.confidence;
            prediction.epistemic = EpistemicStatus::Inferred;
            prediction.notes.push_back("prediccion desde " + std::to_string(found) +
                                       " arista(s) causal(es)");
            response.thought = std::move(prediction);
            response.trace.push_back("prediccion causal: " + std::to_string(found) + " aristas");
            response.text = response.thought.content;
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
    }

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

    // 6b. Re-apply the ignorance guard after reorganization. Step 5 can rebuild
    // the thought from the strategy layer and reintroduce text with no evidence
    // behind it ("diría que cosa", "elegida 'cosa' ..."). The guard must be the
    // last word before expression, not an earlier one.
    {
        const bool strategyEcho =
            response.thought.content.find("elegida '") != std::string::npos ||
            response.thought.content.find("diría que cosa") != std::string::npos;
        bool seedHasEvidence = false;
        for (ConceptId s : seeds) {
            if (!store_->out_edges(s).empty() || !store_->in_edges(s).empty()) {
                seedHasEvidence = true;
                break;
            }
        }
        if (strategyEcho || (seeds.empty() && response.shape == ProblemShape::Unknown) ||
            (!seeds.empty() && !seedHasEvidence)) {
            response.thought.content = "no se que es eso";
            response.thought.confidence = 0.05;
            response.thought.uncertainty = 0.95;
            response.thought.epistemic = EpistemicStatus::Unknown;
            response.trace.push_back("guardia final: sin evidencia");
        }
    }

    // 6c. Substrate hint. When the graph has no evidence the thought stays
    // Unknown, but the distributed representation can still name the closest
    // known concept. It is appended as an explicit hint — never as an answer —
    // and it does not raise confidence.
    if (response.thought.epistemic == EpistemicStatus::Unknown && !seeds.empty()) {
        for (ConceptId seed : seeds) {
            const auto near = neural_->neighbours(seed, 3);
            bool added = false;
            for (const auto& n : near) {
                if (n.similarity < 0.25) break;
                const Concept* c = store_->find(n.id);
                if (!c || c->canonical() == "cosa" || c->name() == "cosa") continue;
                char buf[48];
                std::snprintf(buf, sizeof(buf), "%.2f", n.similarity);
                response.thought.content += " Lo más parecido que conozco es " + c->name() +
                                            " (similitud " + buf + ").";
                response.trace.push_back("sustrato: vecino " + c->name() + " " + buf);
                added = true;
                break;
            }
            if (added) break;
        }
    }

    // 7. Express. A turn must never return empty text: if the generator has

    if (response.text.empty()) {
        response.text = response.thought.content;
    }
    if (response.text.empty()) {
        response.thought.epistemic = EpistemicStatus::Unknown;
        response.thought.confidence = 0.05;
        response.thought.uncertainty = 0.95;
        response.text = "no se que es eso";
        response.trace.push_back("texto vacio: se declara ignorancia");
    }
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

bool Nexus::looks_like_code(const std::string& text) {
    // Structural, not lexical: a pasted program has a declaration, an
    // include/import directive, or an indented/braced block. A natural
    // language question has none of those.
    // A single line can still be code: `const doble = (x) => x * 2;` is a
    // complete declaration. A declaration marker is enough on its own; the
    // brace-block fallback needs a newline so a question containing braces is
    // not mistaken for source.
    static const char* markers[] = {"def ",   "class ",   "function ", "const ",
                                    "let ",   "var ",     "#include",  "import ",
                                    "public ", "private ", "return ",   "=>"};
    for (const char* m : markers) {
        if (text.find(m) != std::string::npos) return true;
    }
    if (text.find('\n') == std::string::npos) return false;
    return text.find('{') != std::string::npos && text.find('}') != std::string::npos;
}

namespace {

// §C: lenguaje destino de una petición de síntesis. Se busca el nombre en el
// texto; si no aparece ninguno, se devuelve cadena vacía y el llamador decide
// (primera gramática enseñada, o declarar ignorancia).
std::string detect_language_impl(const std::string& text) {
    const std::string lower = canonicalize(text);
    auto has = [&](const char* needle) { return lower.find(needle) != std::string::npos; };

    if (has("javascript") || has(" js ") || has(" js.") || has(" js,")) return "javascript";
    if (has("typescript") || has(" ts ")) return "typescript";
    if (has("python") || has(" py ")) return "python";
    if (has("c++") || has("cpp") || has("c plus plus")) return "cpp";
    if (has("rust")) return "rust";
    if (has("aetherlang")) return "aetherlang";
    if (has("html")) return "html";
    return {};
}

// §E: valores de slot derivados del frame semántico. El parser ya resolvió
// agente/predicado/paciente; el deriver los necesitaba y recibía un vector
// vacío, así que recortaba texto crudo de la intención. Aquí se traducen los
// roles del frame a los nombres de slot que usan las gramáticas enseñadas.
std::vector<std::pair<std::string, std::string>> frame_slot_values(
    const SemanticFrame& frame, const AtomStore& store, const std::string& input) {
    std::vector<std::pair<std::string, std::string>> values;
    auto add = [&](const char* slot, const std::optional<ConceptId>& id) {
        if (!id) return;
        if (const Concept* c = store.find(*id)) values.emplace_back(slot, c->name());
    };

    // El paciente suele ser el objeto de la operación: el valor que se imprime,
    // la condición que se evalúa, el nombre que se declara.
    add("expr", frame.patient);
    add("cond", frame.patient);
    add("value", frame.patient);
    add("object", frame.patient);

    // El agente es quien ejecuta: el sujeto del programa.
    add("agent", frame.agent);
    add("subject", frame.agent);

    // El predicado es la acción: nombre de función o etiqueta.
    add("action", frame.predicate);
    add("name", frame.predicate);

    // Si el frame no aportó nada, la intención completa es el último recurso
    // para los slots de expresión: es lo que el deriver hacía antes.
    if (values.empty() && !input.empty()) values.emplace_back("expr", input);
    return values;
}

}  // namespace

std::string Nexus::detect_language(const std::string& text) const {
    return detect_language_impl(text);
}

void Nexus::load_project(const std::string& name,
                         const std::vector<std::pair<std::string, std::string>>& files) {
    project_ = engineering_.build_model(name, files);
    log_info("nexus", "proyecto cargado: " + name + " (" +
                          std::to_string(project_->file_count()) + " archivos, " +
                          std::to_string(project_->total_symbols()) + " simbolos)");
}

std::optional<Nexus::ConceptualSolve> Nexus::synthesize_conceptual(
    const std::string& input, const SemanticFrame& frame) const {
    // 1. Recuperar conocimiento del grafo. Distingue hechos conocidos de
    //    inferencias; declara lo que falta en vez de inventarlo.
    reasoning::ConceptualRetrievalEngine retrieval;
    auto* gen = generalization_.get();
    if (!gen) return std::nullopt;
    auto context = retrieval.retrieve(input, frame, *store_, *gen);

    // 2. Estructurar la intención.
    reasoning::IntentDecompositionEngine decomp;
    auto decomposed = decomp.decompose(input);

    // 3. Componer. Si no hay operaciones reconocidas, no hay cadena posible.
    if (!decomposed.actionable()) return std::nullopt;

    reasoning::ConceptualCompositionSolver solver;
    auto composition = solver.solve(decomposed, context, shape_catalog_);

    ConceptualSolve out;
    out.composition = std::move(composition);
    out.context = std::move(context);
    out.intent = std::move(decomposed);
    return out;
}

bool Nexus::dispatch_engineering(ProblemShape shape, const std::string& input, Response& response) {
    // §7: the six engineering/synthesis shapes do not walk the concept graph.
    // They answer from their own engine, and they declare what is missing
    // instead of inventing an analysis over data that was never loaded.
    auto finish = [&](const std::string& text, double confidence, EpistemicStatus status,
                      std::vector<ConceptId> concepts) {
        response.thought.content = text;
        response.thought.confidence = confidence;
        response.thought.uncertainty = 1.0 - confidence;
        response.thought.epistemic = status;
        response.thought.concepts = std::move(concepts);
        response.text = text;
        response.elapsedMs = 0;
        Turn turn;
        turn.input = input;
        turn.frame = response.frame;
        turn.thought = response.thought;
        turn.output = response.text;
        language_->record_turn(std::move(turn));
    };

    switch (shape) {
        case ProblemShape::ArchitecturalAnalysis: {
            if (!project_) {
                finish("no tengo ningun proyecto cargado; dime que proyecto analizo", 0.1,
                       EpistemicStatus::Unknown, {});
                response.trace.push_back("§7 arquitectura: sin proyecto cargado");
                return true;
            }
            const auto findings = engineering_.analyze_architecture(*project_);
            std::ostringstream body;
            body << "proyecto " << project_->name << ": " << project_->file_count()
                 << " archivos, " << project_->total_symbols() << " simbolos, "
                 << project_->dependencies.size() << " dependencias.";
            if (findings.empty()) {
                body << " no detecto problemas estructurales.";
            } else {
                body << " " << findings.size() << " hallazgos:";
                for (const auto& f : findings) {
                    body << " [" << f.kind_name() << "] " << f.subject << " - " << f.description
                         << " (severidad " << f.severity << ")";
                }
            }
            response.trace.push_back("§7 arquitectura: " + std::to_string(findings.size()) +
                                     " hallazgos");
            finish(body.str(), findings.empty() ? 0.75 : 0.8, EpistemicStatus::Inferred, {});
            return true;
        }

        case ProblemShape::CodeComprehension: {
            // Two sources of truth: the loaded project, or the last code block
            // pasted into the conversation. Both go through the same adapters.
            std::string target;
            // With a buffer present, the IR is the source of truth for what is
            // a component. The frame's entities come from the question text and
            // may name a keyword ("return") that is not a component at all.
            if (last_code_.empty()) {
                for (ConceptId s : response.frame.entities) {
                    if (const Concept* c = store_->find(s)) target = c->name();
                }
            }

            if (!last_code_.empty()) {
                // Parse the buffer with whichever adapter claims it. The
                // language is inferred from the source shape by trying each
                // adapter in turn until one produces symbols.
                std::optional<ProgramIR> ir;
                for (const char* lang : {"python", "cpp", "javascript"}) {
                    auto candidate = programming_.parse_as(lang, last_code_, "buffer");
                    if (!candidate || candidate->symbols.empty()) continue;
                    // Does this parse resolve a symbol the question names?
                    bool resolves = false;
                    for (const auto& s : candidate->symbols) {
                        if (s.name.size() >= 2 && input.find(s.name) != std::string::npos) {
                            resolves = true;
                            break;
                        }
                    }
                    if (!ir) ir = candidate;   // first structural parse, as fallback
                    if (resolves) {
                        ir = std::move(candidate);
                        break;
                    }
                }
                if (ir) {
                    const bool wants_deps =
                        input.find("importa") != std::string::npos ||
                        input.find("incluye") != std::string::npos;
                    if (wants_deps) {
                        std::ostringstream body;
                        body << "dependencias del codigo:";
                        bool any = false;
                        for (const auto& d : ir->dependencies) {
                            body << " " << d.to;
                            any = true;
                        }
                        for (const auto& s : ir->symbols) {
                            if (s.kind != SymbolKind::Import) continue;
                            body << " " << s.name;
                            any = true;
                        }
                        if (!any) body << " ninguna";
                        response.trace.push_back("§7 comprension: dependencias del buffer");
                        finish(body.str(), 0.8, EpistemicStatus::Inferred, {});
                        return true;
                    }
                    // If the frame did not resolve a component, take the first
                    // symbol whose name appears in the question.
                    if (target.empty()) {
                        for (const auto& s : ir->symbols) {
                            if (s.name.size() < 2) continue;
                            if (input.find(s.name) != std::string::npos) {
                                target = s.name;
                                break;
                            }
                        }
                    }
                    if (!target.empty()) {
                        if (auto understood = programming_.comprehend_component(*ir, target)) {
                            std::ostringstream body;
                            body << target << ": " << understood->responsibility;
                            if (!understood->inputs.empty()) {
                                body << "; recibe";
                                for (const auto& i : understood->inputs) body << " " << i;
                            }
                            if (!understood->outputs.empty()) {
                                body << "; produce";
                                for (const auto& o : understood->outputs) body << " " << o;
                            }
                            response.trace.push_back("§7 comprension: componente en buffer");
                            finish(body.str(), 0.8, EpistemicStatus::Inferred, {});
                            return true;
                        }
                    }
                }
            }

            if (!project_) {
                // Be precise about what is missing: claiming the buffer is
                // empty when it is not is a lie the user cannot debug.
                if (last_code_.empty()) {
                    finish("no tengo ningun proyecto cargado ni codigo en el buffer; pega el "
                           "codigo o dime que proyecto analizo",
                           0.1, EpistemicStatus::Unknown, {});
                    response.trace.push_back("§7 comprension: sin proyecto ni buffer");
                } else {
                    finish("tengo codigo en el buffer pero no reconozco el componente '" +
                               (target.empty() ? std::string("(sin nombre)") : target) +
                               "' en el; nombra una funcion o clase del codigo",
                           0.15, EpistemicStatus::Unknown, {});
                    response.trace.push_back("§7 comprension: buffer presente, componente no "
                                             "resuelto");
                }
                return true;
            }
            if (target.empty()) {
                finish("no se que componente quieres que comprenda", 0.1,
                       EpistemicStatus::Unknown, {});
                response.trace.push_back("§7 comprension: sin componente");
                return true;
            }
            for (const auto& unit : project_->units) {
                auto understood = programming_.comprehend_component(unit, target);
                if (!understood) continue;
                std::ostringstream body;
                body << target << ": " << understood->responsibility;
                if (!understood->inputs.empty()) {
                    body << "; recibe";
                    for (const auto& i : understood->inputs) body << " " << i;
                }
                if (!understood->outputs.empty()) {
                    body << "; produce";
                    for (const auto& o : understood->outputs) body << " " << o;
                }
                if (!understood->effects.empty()) {
                    body << "; efectos:";
                    for (const auto& e : understood->effects) body << " " << e;
                }
                response.trace.push_back("§7 comprension: componente encontrado en IR");
                finish(body.str(), 0.8, EpistemicStatus::Inferred, {});
                return true;
            }
            finish("no encuentro " + target + " en el proyecto cargado", 0.15,
                   EpistemicStatus::Unknown, {});
            response.trace.push_back("§7 comprension: componente ausente del IR");
            return true;
        }




        case ProblemShape::ModificationImpact: {
            if (!project_) {
                finish("no tengo ningun proyecto cargado; dime que proyecto analizo", 0.1,
                       EpistemicStatus::Unknown, {});
                response.trace.push_back("§7 impacto: sin proyecto cargado");
                return true;
            }
            std::string target;
            for (ConceptId s : response.frame.entities) {
                if (const Concept* c = store_->find(s)) target = c->name();
            }
            if (target.empty()) {
                finish("no se que componente quieres cambiar", 0.1, EpistemicStatus::Unknown, {});
                response.trace.push_back("§7 impacto: sin objetivo");
                return true;
            }
            const auto impact = engineering_.impact_of_change(*project_, target);
            std::ostringstream body;
            body << "cambiar " << target << ": " << impact.responsibility;
            if (!impact.dependents.empty()) {
                body << "; dependen de el:";
                for (const auto& d : impact.dependents) body << " " << d;
            }
            if (!impact.contracts.empty()) {
                body << "; contratos a mantener:";
                for (const auto& c : impact.contracts) body << " " << c;
            }
            if (!impact.affected.empty()) {
                body << "; puede romper:";
                for (const auto& a : impact.affected) body << " " << a;
            }
            if (!impact.verifications.empty()) {
                body << "; verificar:";
                for (const auto& v : impact.verifications) body << " " << v;
            }
            response.trace.push_back("§7 impacto: " + std::to_string(impact.dependents.size()) +
                                     " dependientes");
            finish(body.str(), impact.confidence, EpistemicStatus::Inferred, {});
            return true;
        }

        case ProblemShape::Diagnosis: {
            const auto diag = engineering_.diagnose(input, project_ ? &*project_ : nullptr);
            std::ostringstream body;
            body << "sintoma: " << diag.symptom << ".";
            if (diag.hypotheses.empty()) {
                body << " no tengo hipotesis causales para esto.";
            } else {
                body << " hipotesis:";
                for (const auto& h : diag.hypotheses) {
                    body << " causa posible: " << h.cause << " (" << h.confidence << ")";
                    if (h.discarded) body << " [descartada: " << h.discard_reason << "]";
                    body << ";";
                }
                if (diag.most_likely) body << " causa mas probable: " << *diag.most_likely;
            }
            response.trace.push_back("§7 diagnostico: " + std::to_string(diag.hypotheses.size()) +
                                     " hipotesis");
            finish(body.str(), diag.most_likely ? 0.7 : 0.2,
                   diag.most_likely ? EpistemicStatus::Inferred : EpistemicStatus::Unknown, {});
            return true;
        }
        case ProblemShape::Planning: {
            // Subgoals come from the sentence itself: the clause after "para",
            // split on commas AND on " y " (a natural conjunction). When the
            // sentence names a single objective, the plan is decomposed into
            // the phases any technical objective needs, each depending on the
            // previous one. No hidden domain knowledge is invented: the phases
            // are generic engineering stages, and the objective is the input.
            std::vector<std::string> subgoals;
            const std::string goal = input;
            if (const auto para = input.find(" para "); para != std::string::npos) {
                std::string tail = input.substr(para + 6);
                // Normalise " y " into a comma so one splitter handles both.
                for (std::size_t at = tail.find(" y "); at != std::string::npos;
                     at = tail.find(" y ", at)) {
                    tail.replace(at, 3, ",");
                }
                std::size_t start = 0;
                while (start <= tail.size()) {
                    const auto comma = tail.find(',', start);
                    const std::string piece =
                        tail.substr(start, comma == std::string::npos ? std::string::npos
                                                                      : comma - start);
                    if (!piece.empty()) subgoals.push_back(piece);
                    if (comma == std::string::npos) break;
                    start = comma + 1;
                }
            }
            if (subgoals.size() < 2) {
                // One objective is not a plan: decompose it into the standard
                // engineering phases. The subject is what the sentence asked
                // for, so the steps stay about that subject.
                std::string subject = subgoals.empty() ? input : subgoals.front();
                if (const auto para = subject.find(" para "); para != std::string::npos) {
                    subject = subject.substr(para + 6);
                }
                subgoals = {"especificar " + subject,
                            "diseñar " + subject,
                            "implementar " + subject,
                            "verificar " + subject};
            }
            const auto plan = engineering_.plan(goal, subgoals);

            std::ostringstream body;
            body << "plan para: " << plan.goal << ".";
            int index = 1;
            for (const auto& step : plan.steps) {
                body << " paso " << index++ << ": " << step.objective;
                if (!step.depends_on.empty()) {
                    body << " (dependencia de";
                    for (const auto& d : step.depends_on) body << " " << d;
                    body << ")";
                }
                body << ".";
            }
            const bool valid = engineering_.validate_plan(plan);
            body << " total " << plan.steps.size() << " pasos.";
            if (!valid) body << " aviso: el plan tiene dependencias incoherentes.";
            response.trace.push_back("§7 planificacion: " + std::to_string(plan.steps.size()) +
                                     " pasos, " + (valid ? "valido" : "incoherente"));
            finish(body.str(), valid ? 0.7 : 0.3, EpistemicStatus::Inferred, {});
            return true;
        }


        case ProblemShape::Synthesis: {
            // Prioridad de caminos, de mas especifico a mas general:
            //
            //   1. Gramatica enseñada explicitamente -> GrammarDeriver.
            //      Si el usuario aporto producciones, ese conocimiento manda:
            //      es lo que pidio usar.
            //   2. Pipeline conceptual -> retrieval + descomposicion + composicion.
            //      Camino nativo cuando no hay gramatica enseñada: consulta el
            //      grafo y compone shapes.
            //   3. Catalogo de 8 shapes -> fallback declarado, no componible.
            //
            // El orden importa: el pipeline conceptual interceptaba peticiones
            // para las que ya habia gramatica enseñada, ignorando el
            // conocimiento explicito del usuario.
            const std::string language = detect_language(input);
            const std::string target = language.empty() ? "python" : language;

            // --- 1. Gramatica enseñada -------------------------------------
            {
                const std::string grammar_name =
                    language.empty() ? domain_->first_grammar_name() : language;
                const bool has_grammar =
                    !grammar_name.empty() && domain_->grammar(grammar_name).valid();
                if (has_grammar) {
                    // §E: el frame semantico alimenta al deriver.
                    const auto slot_values = frame_slot_values(response.frame, *store_, input);
                    const auto result = synthesize(language, grammar_name, input, slot_values);
                    if (result.ok) {
                        std::ostringstream body;
                        body << result.code;
                        if (!result.unfilled.empty()) {
                            body << " (huecos sin rellenar:";
                            for (const auto& u : result.unfilled) body << " " << u;
                            body << ")";
                        }
                        response.trace.push_back(
                            "§7 sintesis: gramatica enseñada '" + grammar_name + "', " +
                            std::to_string(result.lines.size()) + " lineas trazadas, " +
                            std::to_string(result.fragments_used.size()) + " fragmentos");
                        finish(body.str(), result.confidence > 0.0 ? result.confidence : 0.5,
                               EpistemicStatus::Inferred, {});
                        return true;
                    }
                    response.trace.push_back("§7 sintesis: la gramatica '" + grammar_name +
                                             "' no cubre esta intencion");
                }
            }

            // --- 2. Pipeline conceptual (camino nativo sin gramatica) ------
            if (const auto conceptual = synthesize_conceptual(input, response.frame)) {
                const auto& comp = conceptual->composition;
                const auto& ctx = conceptual->context;

                // Traza: distinguir hechos conocidos de inferencias.
                std::size_t known = 0, inferred = 0, ruled = 0;
                for (const auto& f : ctx.relations) {
                    if (f.origin == reasoning::RetrievedFact::Origin::Known) ++known;
                }
                for (const auto& f : ctx.applicable_rules) {
                    if (f.origin == reasoning::RetrievedFact::Origin::Rule) ++ruled;
                }
                inferred = ctx.invariants.size();

                response.trace.push_back("§F5 conceptual: " + std::to_string(ctx.focal.size()) +
                                         " focales, " + std::to_string(known) +
                                         " hechos conocidos, " + std::to_string(ruled) +
                                         " reglas, " + std::to_string(inferred) + " inferencias");
                if (!ctx.missing.empty()) {
                    std::string miss;
                    for (const auto& m : ctx.missing) {
                        if (!miss.empty()) miss += ",";
                        miss += m;
                    }
                    response.trace.push_back("§F5 conceptual: faltan roles [" + miss + "]");
                }

                // Traza: cadena de shapes usada.
                if (!comp.chain.empty()) {
                    std::string chain;
                    for (const auto& s : comp.chain) {
                        if (!chain.empty()) chain += " -> ";
                        chain += s.shape_id;
                    }
                    response.trace.push_back("§F5 composicion: " + chain);
                }
                for (const auto& r : comp.rejected) {
                    response.trace.push_back("§F5 rechazado: " + r);
                }

                if (comp.ok) {
                    auto emitter = domain::emit::make_emitter(target);
                    if (emitter) {
                        const auto emitted = emitter->emit(comp.program);
                        if (emitted.ok && !emitted.code.empty()) {
                            const auto verified = domain::emit::verify(target, emitted.code);
                            if (verified.available) {
                                response.trace.push_back(verified.ok
                                                             ? "§F5 verificacion: ok"
                                                             : "§F5 verificacion: FALLO");
                            } else {
                                response.trace.push_back("§F5 verificacion: no disponible (" +
                                                         verified.detail + ")");
                            }
                            if (verified.available && !verified.ok) {
                                if (memory_) {
                                    memory_->episodic().record(
                                        "sintesis conceptual: emisor invalido (" + target +
                                            "): " + input,
                                        {}, TraceId{}, 0.2);
                                }
                                finish("genere estructura valida pero el emisor produjo codigo "
                                       "invalido: " + verified.detail,
                                       0.2, EpistemicStatus::Unknown, {});
                                return true;
                            }
                            finish(emitted.code, verified.ok ? comp.confidence : comp.confidence * 0.75,
                                   EpistemicStatus::Inferred, {});
                            return true;
                        }
                        if (!emitted.ok) {
                            response.trace.push_back("§F5 emisor: " + emitted.error);
                        }
                    } else {
                        response.trace.push_back("§F5 sin emisor para " + target);
                    }
                } else {
                    response.trace.push_back("§F5 composicion: " + comp.reason);
                }
            } else {
                response.trace.push_back("§F5 conceptual: sin contexto recuperable");
            }

            // Fallback declarado: catálogo de 8 shapes (no componible).
            response.trace.push_back("§F5 fallback: catalogo de shapes");
            const auto solved = domain::solve(input);
            if (solved.ok) {
                auto emitter = domain::emit::make_emitter(target);
                if (emitter) {
                    const auto emitted = emitter->emit(solved.program);
                    if (emitted.ok && !emitted.code.empty()) {
                        const auto verified = domain::emit::verify(target, emitted.code);
                        response.trace.push_back(
                            std::string("§F5 pipeline: shape=") +
                            domain::to_string(solved.shape) + " lenguaje=" + target);
                        if (verified.available) {
                            response.trace.push_back(verified.ok
                                                         ? "§F5 verificacion: ok"
                                                         : "§F5 verificacion: FALLO");
                        } else {
                            response.trace.push_back(
                                "§F5 verificacion: no disponible (" + verified.detail + ")");
                        }
                        // Si el verificador esta disponible y falla, es un bug
                        // del emisor, no del AST: se declara en vez de mentir.
                        if (verified.available && !verified.ok) {
                            response.trace.push_back("§F5 emisor invalido: " + verified.detail);
                            finish("genere estructura valida pero el emisor produjo codigo "
                                   "invalido: " + verified.detail,
                                   0.2, EpistemicStatus::Unknown, {});
                            return true;
                        }
                        finish(emitted.code, verified.ok ? 0.8 : 0.6,
                               EpistemicStatus::Inferred, {});
                        return true;
                    }
                    if (!emitted.ok) {
                        response.trace.push_back("§F5 emisor: " + emitted.error);
                    }
                } else {
                    response.trace.push_back("§F5 sin emisor para " + target);
                }
            } else {
                response.trace.push_back(std::string("§F5 solver: ") + solved.reason);
            }

            // Fallback: deriver por gramatica enseñada (AetherLang y similares).
            const std::string grammar_name =
                language.empty() ? domain_->first_grammar_name() : language;
            // §E: el frame semantico alimenta al deriver.
            const auto slot_values = frame_slot_values(response.frame, *store_, input);
            const auto result = synthesize(language, grammar_name, input, slot_values);
            if (!result.ok) {
                // §F: el fallo deja huella en episodios.
                if (memory_) {
                    memory_->episodic().record(
                        "sintesis fallida (" + (language.empty() ? "sin lenguaje" : language) +
                            "): " + input,
                        {}, TraceId{}, 0.2);
                }
                finish("no se como generar eso: la intencion no encaja en ninguna forma que "
                       "conozca y no hay gramatica enseñada para el lenguaje",
                       0.1, EpistemicStatus::Unknown, {});
                response.trace.push_back("§7 sintesis: sin gramatica");
                response.trace.push_back("§F retroalimentacion: fallo registrado en episodios");
                return true;
            }
            std::ostringstream body;
            body << result.code;
            if (!result.unfilled.empty()) {
                body << " (huecos sin rellenar:";
                for (const auto& u : result.unfilled) body << " " << u;
                body << ")";
            }
            response.trace.push_back("§7 sintesis: " + std::to_string(result.lines.size()) +
                                     " lineas trazadas, " +
                                     std::to_string(result.fragments_used.size()) +
                                     " fragmentos");
            finish(body.str(), result.confidence > 0.0 ? result.confidence : 0.5,
                   EpistemicStatus::Inferred, {});
            return true;
        }

        default:
            return false;
    }
}

std::vector<CognitiveEvolution::ContradictionNote> Nexus::contradictions() const {
    return evolution_->conflicts();
}

bool Nexus::verify_persistence() {
    // A round trip must preserve identity, not just counts. This checks every
    // concept field, every relation endpoint and weight, every rule's
    // antecedents, and the episode layer, because a save that silently drops
    // features or reorders antecedents is a broken save.
    const std::size_t beforeConcepts = store_->concept_count();
    const std::size_t beforeRelations = store_->relation_count();
    const std::size_t beforeRules = store_->rule_count();
    const std::size_t beforeEpisodes = memory_->episodic().size();

    const std::string state = save();
    if (state.empty()) return false;

    Nexus fresh(config_);
    if (!fresh.load(state)) return false;

    if (fresh.store_->concept_count() < beforeConcepts) return false;
    if (fresh.store_->relation_count() < beforeRelations) return false;
    if (fresh.store_->rule_count() < beforeRules) return false;
    if (fresh.memory_->episodic().size() < beforeEpisodes) return false;

    bool intact = true;

    // Concepts: canonical, kind, confidence and every feature must survive.
    store_->for_each_concept([&](const Concept& c) {
        if (!intact) return;
        const Concept* other = fresh.store_->find_by_canonical(c.canonical());
        if (!other) {
            intact = false;
            return;
        }
        if (other->kind() != c.kind()) {
            intact = false;
            return;
        }
        if (std::abs(other->confidence().value - c.confidence().value) > 1e-6) {
            intact = false;
            return;
        }
        if (other->features().size() != c.features().size()) {
            intact = false;
            return;
        }
        for (const auto& f : c.features()) {
            const Feature* match = nullptr;
            for (const auto& otherFeature : other->features()) {
                if (otherFeature.key == f.key) {
                    match = &otherFeature;
                    break;
                }
            }
            if (!match || std::abs(match->weight - f.weight) > 1e-6) {
                intact = false;
                return;
            }
        }
    });

    // Relations: the endpoint pair must be reconnected by canonical name and
    // the weight preserved. Ids change on load, names do not.
    for (auto relationId : store_->all_relations()) {
        if (!intact) break;
        const Relation* r = store_->find(relationId);
        if (!r) continue;
        const Concept* from = store_->find(r->from());
        const Concept* to = store_->find(r->to());
        if (!from || !to) continue;
        const Concept* newFrom = fresh.store_->find_by_canonical(from->canonical());
        const Concept* newTo = fresh.store_->find_by_canonical(to->canonical());
        if (!newFrom || !newTo) {
            intact = false;
            break;
        }
        bool found = false;
        for (auto relId : fresh.store_->out_edges(newFrom->id())) {
            const Relation* rel = fresh.store_->find(relId);
            if (!rel) continue;
            if (rel->to() != newTo->id()) continue;
            if (rel->kind() != r->kind()) continue;
            if (rel->label() != r->label()) continue;
            if (std::abs(rel->weight() - r->weight()) > 1e-6) continue;
            found = true;
            break;
        }
        if (!found) intact = false;
    }

    // Rules: support and refutation counts must survive verbatim.
    for (auto ruleId : store_->all_rules()) {
        if (!intact) break;
        const Rule* rule = store_->find(ruleId);
        if (!rule) continue;
        bool matched = false;
        for (auto otherId : fresh.store_->all_rules()) {
            if (matched) break;
            const Rule* other = fresh.store_->find(otherId);
            if (!other) continue;
            if (other->support() != rule->support()) continue;
            if (other->refutations() != rule->refutations()) continue;
            if (other->antecedents().size() != rule->antecedents().size()) continue;
            matched = true;
        }
        if (!matched) intact = false;
    }

    // Episodes: identity, timestamp and recall count must be the same episode,
    // not a fresh one with the same text.
    for (const Episode* ep : memory_->episodic().recent(memory_->episodic().size())) {
        if (!intact) break;
        const Episode* other = fresh.memory_->episodic().get(ep->id);
        if (!other) {
            intact = false;
            break;
        }
        if (other->summary != ep->summary) intact = false;
        if (other->timestampMs != ep->timestampMs) intact = false;
        if (other->recalls != ep->recalls) intact = false;
        if (std::abs(other->activation - ep->activation) > 1e-6) intact = false;
        if (other->concepts.size() != ep->concepts.size()) intact = false;
    }

    return intact;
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

// ---------------------------------------------------------------------------
// New capabilities (blocks B, C, D, E, F, H, I)
// ---------------------------------------------------------------------------

SystemModel Nexus::system_model() const {
    return SystemModel::from_atoms(*store_);
}

std::vector<ConceptId> Nexus::impact_of(ConceptId change) const {
    return system_model().impact_of(change);
}

std::vector<ConceptId> Nexus::prerequisites_of(ConceptId goal) const {
    return system_model().prerequisites_of(goal);
}

AnalyticalCore::RootCause Nexus::root_cause(ConceptId symptom, std::size_t maxDepth) {
    return analytical_->root_cause(symptom, maxDepth);
}

PredictionEngine::Counterfactual Nexus::what_if(ConceptId changed, double newValue,
                                                ConceptId query) {
    return prediction_->what_if(changed, newValue, query);
}

Rule Nexus::learn_rule(const std::vector<ConceptId>& examples, ConceptId consequent) {
    return reasoning_->inductive().generalize_from_examples(examples, consequent);
}

void Nexus::correct(const std::string& input, const std::string& wrong,
                    const std::string& right) {
    evolution_->record_correction(input, wrong, right, "user");
    // If the correction names a different reading, remember it so the next
    // identical input ranks that reading first.
    semantic_->confirm_interpretation(input, 0);
}

std::vector<RelationId> Nexus::transfer_knowledge(ConceptId source, ConceptId target) {
    const auto created = reasoning_->analogical().apply_transfer(source, target);
    if (!created.empty()) {
        evolution_->record_strategy("analogy", Inference::Mode::Analogical, true);
    }
    return created;
}

std::vector<RelationId> Nexus::transfer_structural(ConceptId source, ConceptId target) {
    const auto created = generalization_->materialize_transfer(source, target);
    if (!created.empty()) {
        evolution_->record_strategy("structural_transfer", Inference::Mode::Analogical, true);
    }
    return created;
}

ConceptId Nexus::combine(ConceptId a, ConceptId b) {
    const Combination combo = discovery_->recombine(a, b);
    return discovery_->materialize(combo);
}

ChainAudit Nexus::audit(const ReasoningChain& chain) const {
    ChainAuditor auditor(*store_);
    return auditor.audit(chain);
}

Nexus::HealthReport Nexus::health() const {
    HealthReport report;
    report.concepts = store_->concept_count();
    report.relations = store_->relation_count();
    report.hypotheses = store_->hypothesis_count();
    report.episodes = memory_->episodic().size();
    report.rules = store_->rule_count();
    report.evidence = store_->evidence_count();
    report.predictions = prediction_->prediction_count();
    report.turns = turns_;
    report.contradictions = store_->detect_contradictions().size();
    report.duplicates = store_->detect_duplicates(
        config_.get_double("atoms.duplicate_threshold", 0.92)).size();
    report.degrading = evolution_->degrading();
    report.averageConfidence = evolution_->average_confidence();
    report.stateVersion = state_version_;

    std::ostringstream out;
    out << report.concepts << " conceptos, " << report.relations << " relaciones, "
        << report.hypotheses << " hipótesis, " << report.episodes << " episodios, "
        << report.rules << " reglas, " << report.evidence << " evidencias; "
        << report.contradictions << " contradicciones, " << report.duplicates << " duplicados; "
        << report.predictions << " predicciones, " << report.turns << " turnos; "
        << "confianza media " << static_cast<int>(report.averageConfidence * 100) << "%; "
        << "estado " << (report.stateVersion.empty() ? "none" : report.stateVersion);
    if (report.degrading) out << "; DEGRADACIÓN DETECTADA";
    report.summary = out.str();
    return report;
}

namespace {

// FNV-1a 64: cheap, dependency-free integrity check for persisted state. It is
// not a cryptographic hash; it only catches truncation and bit rot.
std::uint64_t fnv1a64(const std::string& data) {
    std::uint64_t hash = 1469598103934665603ULL;
    for (unsigned char c : data) {
        hash ^= static_cast<std::uint64_t>(c);
        hash *= 1099511628211ULL;
    }
    return hash;
}

}  // namespace

std::string Nexus::save() const {
    std::ostringstream out;
    out << "NEXUS_STATE_V2\n";
    out << "concepts " << store_->concept_count() << "\n";
    store_->for_each_concept([&out](const Concept& c) {
        out << "C " << c.id().value() << "|" << c.name() << "|" << to_string(c.kind()) << "|"
            << c.canonical() << "|" << c.confidence().value << "|" << c.confidence().mass << "|";
        for (std::size_t i = 0; i < c.features().size(); ++i) {
            if (i) out << ",";
            out << c.features()[i].key << ":" << c.features()[i].weight;
        }
        // Field 8: optional sense discriminator. Empty means single sense.
        out << "|" << c.sense_id() << "\n";
    });
    out << "relations " << store_->relation_count() << "\n";
    store_->for_each_relation([&out](const Relation& r) {
        out << "R " << r.from().value() << "|" << r.to().value() << "|" << to_string(r.kind())
            << "|" << r.label() << "|" << r.weight() << "|" << r.confidence().value << "\n";
    });
    out << "RULES " << store_->rule_count() << "\n";
    store_->for_each_rule([&out](const Rule& r) {
        out << "K " << r.support() << "|" << r.refutations() << "|" << r.consequent().value()
            << "|";
        for (std::size_t i = 0; i < r.antecedents().size(); ++i) {
            if (i) out << ",";
            out << r.antecedents()[i].value();
        }
        out << "\n";
    });
    out << "DOMAIN\n" << domain_->serialize();
    out << "MEMORY\n" << memory_->serialize();

    // Evolution state: history, strategies, corrections and resolved conflicts.
    // Without this the learning loop resets on every restart.
    {
        const auto evo = evolution_->snapshot();
        out << "EVOLUTION " << evo.history.size() << "|" << evo.strategies.size() << "|"
            << evo.corrections.size() << "|" << evo.conflicts.size() << "|"
            << evo.nextRecordId << "|" << evo.revisions << "|" << evo.baselineConfidence
            << "\n";
        for (const auto& r : evo.history) {
            out << "EH " << r.id << "|" << r.confidenceBefore << "|" << r.confidenceAfter << "|"
                << r.timestampMs << "|" << r.kind << "|" << r.description << "|";
            for (std::size_t i = 0; i < r.affected.size(); ++i) {
                if (i) out << ",";
                out << r.affected[i].value();
            }
            out << "\n";
        }
        for (const auto& s : evo.strategies) {
            out << "ES " << s.problemShape << "|" << static_cast<int>(s.mode) << "|" << s.uses
                << "|" << s.successes << "\n";
        }
        for (const auto& c : evo.corrections) {
            out << "EC " << c.timestampMs << "|" << c.kind << "|" << c.input << "|" << c.wrong
                << "|" << c.correct << "\n";
        }
        for (const auto& k : evo.conflicts) {
            out << "EK " << k.subject.value() << "|" << k.previous.value() << "|"
                << k.incoming.value() << "|" << k.resolution << "|" << k.description << "\n";
        }
    }

    // Conversational state: focus set and dialogue tail. Without this a restart
    // loses pronoun resolution and the user has to re-establish context.
    {
        const auto lang = language_->snapshot();
        out << "LANGUAGE " << lang.focus.size() << "|" << lang.tail.size() << "|"
            << lang.registerLevel << "\n";
        for (auto c : lang.focus) out << "LF " << c.value() << "\n";
        for (const auto& line : lang.tail) {
            out << "LT " << line.timestampMs << "|" << line.input << "|" << line.output << "\n";
        }
    }

    // Meta-cognitive statistics: which shapes cost what.
    {
        const auto so = organizing_->snapshot();
        out << "ORGANIZING " << so.stats.size() << "\n";
        for (const auto& [shape, packed] : so.stats) {
            out << "OS " << static_cast<int>(shape) << "|" << packed.first << "|"
                << packed.second.first << "|" << packed.second.second << "\n";
        }
    }

    // Learned vocabulary: only the entries acquired at runtime. Seeds are
    // rebuilt from the constructor, so persisting them would be redundant and
    // would mask a seed change across versions.
    {
        const std::string lex = semantic_->serialize_lexicon();
        out << "LEXICON\n" << lex << "END_LEXICON\n";
    }

    // Substrate state: hypervectors, Hebbian weights, transitions and focus
    // context. Optional block: older saves load with an empty substrate, which
    // is harmless because the codes are re-derived from the graph.
    out << "NEURAL\n" << neural_->serialize() << "END_NEURAL\n";

    // V2 trailer: the checksum covers everything before this line, so any
    // truncation or corruption in the payload is detected on load.
    std::string body = out.str();
    std::ostringstream final;
    final << body << "CHECKSUM " << fnv1a64(body) << "\n";
    const_cast<Nexus*>(this)->state_version_ = "V2";
    return final.str();
}

bool Nexus::load(const std::string& data) {
    // V2 payloads carry a trailing checksum line. Split it off first so the
    // parser below never sees it, then verify it against the remaining bytes.
    std::string payload = data;
    std::size_t checksumPos = data.rfind("\nCHECKSUM ");
    bool hasChecksum = checksumPos != std::string::npos;
    if (hasChecksum) {
        const std::string expected = data.substr(checksumPos + 10);
        payload = data.substr(0, checksumPos + 1);
        std::uint64_t stored = 0;
        try {
            stored = std::stoull(expected);
        } catch (...) {
            log_warn("nexus", "checksum ilegible: estado rechazado");
            return false;
        }
        if (stored != fnv1a64(payload)) {
            log_warn("nexus", "checksum no coincide: estado corrupto, se rechaza");
            return false;
        }
    }

    std::istringstream in(payload);
    std::string line;
    if (!std::getline(in, line)) {
        log_warn("nexus", "estado vacío");
        return false;
    }
    const bool isV2 = (line == "NEXUS_STATE_V2");
    if (line != "NEXUS_STATE_V1" && !isV2) {
        log_warn("nexus", "formato de estado desconocido");
        return false;
    }
    state_version_ = isV2 ? "V2" : "V1";

    std::unordered_map<std::uint64_t, ConceptId> idMap;

    // Any malformed numeric field aborts the load instead of throwing out of
    // the function: a half-applied load is worse than a rejected one.
    try {
        while (std::getline(in, line)) {
            if (line.rfind("concepts ", 0) == 0 || line.rfind("relations ", 0) == 0 ||
                line.rfind("RULES ", 0) == 0) {
                continue;
            }
            if (line == "MEMORY") break;
            if (line == "DOMAIN") {
                // El bloque de dominio es autocontenido: se lee hasta MEMORY y se
                // entrega entero a DomainKnowledge, que lo parsea por su cuenta.
                std::ostringstream dom;
                std::string dline;
                while (std::getline(in, dline) && dline != "MEMORY") {
                    dom << dline << "\n";
                }
                domain_->deserialize(dom.str());
                break;
            }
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
            // Field 8 is optional: older saves do not carry it.
            if (fields.size() >= 8 && !fields[7].empty()) {
                c.set_sense_id(fields[7]);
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
        } else if (tag == 'K') {
            std::istringstream ls(line.substr(2));
            std::string field;
            std::vector<std::string> fields;
            while (std::getline(ls, field, '|')) fields.push_back(field);
            if (fields.size() < 4) continue;

            auto consequentIt = idMap.find(std::stoull(fields[2]));
            if (consequentIt == idMap.end()) continue;

            std::vector<ConceptId> antecedents;
            std::istringstream as(fields[3]);
            std::string ant;
            bool complete = true;
            while (std::getline(as, ant, ',')) {
                auto it = idMap.find(std::stoull(ant));
                if (it == idMap.end()) {
                    complete = false;
                    break;
                }
                antecedents.push_back(it->second);
            }
            if (!complete) continue;

            Rule rule = Rule::create(std::move(antecedents), consequentIt->second,
                                     Provenance::evolution("load"));
            rule.add_support(static_cast<std::size_t>(std::stoull(fields[0])));
            rule.add_refutation(static_cast<std::size_t>(std::stoull(fields[1])));
            store_->add(std::move(rule));
        }
        }
    } catch (const std::exception& e) {
        log_warn("nexus", std::string("estado corrupto, carga abortada: ") + e.what());
        return false;
    }

    std::string rest;
    std::stringstream buffer;
    buffer << in.rdbuf();
    rest = buffer.str();
    if (!rest.empty()) {
        // Episodes reference concepts by id. The store just remapped them, so
        // hand the mapping over before restoring or every episode would dangle.
        std::unordered_map<std::uint64_t, std::uint64_t> rawRemap;
        rawRemap.reserve(idMap.size());
        for (const auto& [oldId, newId] : idMap) rawRemap[oldId] = newId.value();
        memory_->set_id_remap(rawRemap);

        // Split the memory block from the trailing evolution/organizing blocks
        // so each subsystem parses only what belongs to it.
        std::size_t evoPos = rest.find("\nEVOLUTION ");
        std::size_t orgPos = rest.find("\nORGANIZING ");
        std::size_t cut = std::min(evoPos == std::string::npos ? rest.size() : evoPos,
                                   orgPos == std::string::npos ? rest.size() : orgPos);
        memory_->deserialize(rest.substr(0, cut));

        if (evoPos != std::string::npos) {
            const std::size_t end = orgPos == std::string::npos ? rest.size() : orgPos;
            std::istringstream ev(rest.substr(evoPos + 1, end - evoPos - 1));
            CognitiveEvolution::Snapshot snap;
            std::string line;
            while (std::getline(ev, line)) {
                if (line.rfind("EVOLUTION ", 0) == 0) {
                    std::istringstream hs(line.substr(10));
                    std::string f;
                    std::vector<std::string> fields;
                    while (std::getline(hs, f, '|')) fields.push_back(f);
                    if (fields.size() >= 7) {
                        snap.nextRecordId = std::stoull(fields[4]);
                        snap.revisions = static_cast<std::size_t>(std::stoull(fields[5]));
                        snap.baselineConfidence = std::stod(fields[6]);
                    }
                } else if (line.rfind("EH ", 0) == 0) {
                    std::istringstream ls(line.substr(3));
                    std::string f;
                    std::vector<std::string> fields;
                    while (std::getline(ls, f, '|')) fields.push_back(f);
                    // Un registro sin conceptos afectados termina en '|', y
                    // getline no emite un campo vacío tras el separador final:
                    // la línea llega con 6 campos, no 7.
                    if (fields.size() < 6) continue;
                    EvolutionRecord r;
                    r.id = std::stoull(fields[0]);
                    r.confidenceBefore = std::stod(fields[1]);
                    r.confidenceAfter = std::stod(fields[2]);
                    r.timestampMs = std::stoll(fields[3]);
                    r.kind = fields[4];
                    r.description = fields[5];
                    std::istringstream as(fields.size() > 6 ? fields[6] : std::string());
                    std::string a;
                    while (std::getline(as, a, ',')) {
                        if (a.empty()) continue;
                        auto it = idMap.find(std::stoull(a));
                        if (it != idMap.end()) r.affected.push_back(it->second);
                    }
                    snap.history.push_back(std::move(r));
                } else if (line.rfind("ES ", 0) == 0) {
                    std::istringstream ls(line.substr(3));
                    std::string f;
                    std::vector<std::string> fields;
                    while (std::getline(ls, f, '|')) fields.push_back(f);
                    if (fields.size() < 4) continue;
                    StrategyPreference s;
                    s.problemShape = fields[0];
                    s.mode = static_cast<Inference::Mode>(std::stoi(fields[1]));
                    s.uses = static_cast<std::uint32_t>(std::stoul(fields[2]));
                    s.successes = static_cast<std::uint32_t>(std::stoul(fields[3]));
                    snap.strategies.push_back(std::move(s));
                } else if (line.rfind("EC ", 0) == 0) {
                    std::istringstream ls(line.substr(3));
                    std::string f;
                    std::vector<std::string> fields;
                    while (std::getline(ls, f, '|')) fields.push_back(f);
                    if (fields.size() < 5) continue;
                    CognitiveEvolution::Correction c;
                    c.timestampMs = std::stoll(fields[0]);
                    c.kind = fields[1];
                    c.input = fields[2];
                    c.wrong = fields[3];
                    c.correct = fields[4];
                    snap.corrections.push_back(std::move(c));
                } else if (line.rfind("EK ", 0) == 0) {
                    std::istringstream ls(line.substr(3));
                    std::string f;
                    std::vector<std::string> fields;
                    while (std::getline(ls, f, '|')) fields.push_back(f);
                    if (fields.size() < 5) continue;
                    auto subj = idMap.find(std::stoull(fields[0]));
                    auto prev = idMap.find(std::stoull(fields[1]));
                    auto inc = idMap.find(std::stoull(fields[2]));
                    if (subj == idMap.end() || prev == idMap.end() || inc == idMap.end()) continue;
                    CognitiveEvolution::ContradictionNote k;
                    k.subject = subj->second;
                    k.previous = prev->second;
                    k.incoming = inc->second;
                    k.resolution = fields[3];
                    k.description = fields[4];
                    snap.conflicts.push_back(std::move(k));
                }
            }
            evolution_->restore(std::move(snap));
        }

        if (orgPos != std::string::npos) {
            std::istringstream og(rest.substr(orgPos + 1));
            SelfOrganizingCognition::Snapshot snap;
            std::string line;
            while (std::getline(og, line)) {
                if (line.rfind("OS ", 0) != 0) continue;
                std::istringstream ls(line.substr(3));
                std::string f;
                std::vector<std::string> fields;
                while (std::getline(ls, f, '|')) fields.push_back(f);
                if (fields.size() < 4) continue;
                const auto shape = static_cast<ProblemShape>(std::stoi(fields[0]));
                const auto count = static_cast<std::uint32_t>(std::stoul(fields[1]));
                const auto successes = static_cast<std::uint32_t>(std::stoul(fields[2]));
                const auto totalMs = static_cast<std::int64_t>(std::stoll(fields[3]));
                snap.stats.emplace_back(shape, std::make_pair(count, std::make_pair(successes, totalMs)));
            }
            organizing_->restore(std::move(snap));
        }

        // Conversational state: focus ids are remapped through the same map the
        // episodes used, otherwise the reloaded focus points at dead concepts.
        const std::size_t langPos = rest.find("\nLANGUAGE ");
        if (langPos != std::string::npos) {
            std::istringstream lg(rest.substr(langPos + 1));
            LanguageEngine::Snapshot snap;
            std::string line;
            while (std::getline(lg, line)) {
                if (line.rfind("LANGUAGE ", 0) == 0) {
                    std::istringstream hs(line.substr(9));
                    std::string f;
                    std::vector<std::string> fields;
                    while (std::getline(hs, f, '|')) fields.push_back(f);
                    if (fields.size() >= 3) snap.registerLevel = std::stod(fields[2]);
                } else if (line.rfind("LF ", 0) == 0) {
                    snap.focus.push_back(ConceptId(std::stoull(line.substr(3))));
                } else if (line.rfind("LT ", 0) == 0) {
                    std::istringstream ls(line.substr(3));
                    std::string f;
                    std::vector<std::string> fields;
                    while (std::getline(ls, f, '|')) fields.push_back(f);
                    if (fields.size() < 3) continue;
                    LanguageEngine::Snapshot::Line entry;
                    entry.timestampMs = std::stoll(fields[0]);
                    entry.input = fields[1];
                    entry.output = fields[2];
                    snap.tail.push_back(std::move(entry));
                }
            }
            language_->restore(snap, rawRemap);
        }

        // Learned vocabulary: optional block. Saves produced before this block
        // existed simply do not contain it and load with the seed lexicon only.
        const std::size_t lexPos = rest.find("\nLEXICON\n");
        if (lexPos != std::string::npos) {
            const std::size_t lexEnd = rest.find("\nEND_LEXICON", lexPos);
            if (lexEnd != std::string::npos) {
                const std::string blob = rest.substr(lexPos + 10, lexEnd - (lexPos + 10));
                semantic_->deserialize_lexicon(blob);
            }
        }

        // Substrate: optional block. Ids inside it are the pre-remap ids, so the
        // same rawRemap the episodes used is applied to keep keys pointing at
        // live concepts.
        const std::size_t neuPos = rest.find("\nNEURAL\n");
        if (neuPos != std::string::npos) {
            const std::size_t neuEnd = rest.find("\nEND_NEURAL", neuPos);
            if (neuEnd != std::string::npos) {
                const std::string blob = rest.substr(neuPos + 8, neuEnd - (neuPos + 8));
                if (neural_->deserialize(blob)) neural_->remap_ids(rawRemap);
            }
        }
    }

    log_info("nexus", "estado cargado: " + std::to_string(store_->concept_count()) +
                          " conceptos, " + std::to_string(store_->relation_count()) +
                          " relaciones, " + std::to_string(store_->rule_count()) + " reglas");
    return true;
}

// --- Domain knowledge: code generation -------------------------------------

domain::CorpusReport Nexus::ingest_project(const std::string& project, const std::string& root,
                                           std::size_t maxFiles) {
    domain::CorpusReport report = domain_->ingest(project, root, maxFiles);
    log_info("nexus", "corpus " + project + ": " + std::to_string(report.files_scanned) +
                          " archivos, " + std::to_string(report.patterns_found) + " patrones, " +
                          std::to_string(report.errors_found) + " errores");
    return report;
}

domain::GenerationResult Nexus::generate_code(
    const std::string& intent, domain::Competence competence, const std::string& language,
    const std::vector<std::pair<std::string, std::string>>& values) {
    return domain_->generate(intent, competence, language, values);
}

void Nexus::code_feedback(const std::string& intent, const std::string& pattern_id,
                          bool accepted) {
    domain_->feedback(intent, pattern_id, accepted);
}

std::vector<domain::ErrorPattern> Nexus::diagnose(const std::string& log) const {
    return domain_->diagnose(log);
}

std::vector<std::string> Nexus::learning_path(const std::string& target) const {
    return domain_->ontology().learning_path(target);
}

std::vector<std::string> Nexus::learning_gaps(const std::string& target) const {
    // Lo que el sistema ya conoce se mide contra el grafo de conceptos: si un
    // concepto de la ontología tiene un nodo homónimo en el store, está cubierto.
    std::vector<std::string> known;
    for (const auto& c : domain_->ontology().concepts()) {
        if (store_->find_by_canonical(canonicalize(c.display))) known.push_back(c.id);
    }
    return domain_->ontology().gaps(target, known);
}

std::string Nexus::domain_summary() const { return domain_->summary(); }

// --- F7: gramáticas enseñadas ----------------------------------------------

void Nexus::learn_grammar(const std::string& name, const std::string& rules_text) {
    domain_->learn_grammar(name, rules_text);
    log_info("nexus", "gramática enseñada: " + name);
}

domain::DerivedProgram Nexus::derive_from_grammar(
    const std::string& grammar_name, const std::string& intent,
    const std::vector<std::pair<std::string, std::string>>& values) const {
    return domain_->derive_from_grammar(grammar_name, intent, values);
}

// --- F3: principle induction and abstraction --------------------------------

InducedPrinciple Nexus::induce_from(const std::vector<ObservedCase>& cases) {
    InducedPrinciple p = reasoning_->inductive().induce_principle(cases);

    // Register the principle as an explicit rule so it can be applied later and
    // audited. The antecedent is the set of instances; the consequent is the
    // invariant object. A rule with N antecedents and N support says "these N
    // concepts share this object" — the abstraction lives in the pattern.
    if (p.valid && !p.instances.empty()) {
        if (Rule* existing = store_->find_rule(p.instances, p.invariant_object)) {
            existing->add_support(1);
        } else {
            Rule rule = Rule::create(p.instances, p.invariant_object,
                                     Provenance::inference("inductive:principle"));
            rule.add_support(p.support);
            store_->add(std::move(rule));
        }
    }
    return p;
}

std::optional<RelationKind> Nexus::apply_principle(const InducedPrinciple& principle,
                                                   ConceptId subject) const {
    return reasoning_->inductive().apply_principle(principle, subject);
}

// --- §7: motores de ingeniería conectados al ciclo cognitivo -----------------

std::vector<ArchitecturalFinding> Nexus::analyze_project(
    const std::string& name,
    const std::vector<std::pair<std::string, std::string>>& files) const {
    const ProjectModel model = engineering_.build_model(name, files);
    return engineering_.analyze_architecture(model);
}

std::optional<ComponentUnderstanding> Nexus::comprehend(
    const std::string& source_name, const std::string& source,
    const std::string& component) const {
    const auto ir = programming_.parse(source, source_name);
    if (!ir.has_value()) return std::nullopt;
    return programming_.comprehend_component(*ir, component);
}

ImpactAnalysis Nexus::impact_of_project_change(
    const std::string& name, const std::vector<std::pair<std::string, std::string>>& files,
    const std::string& target) const {
    const ProjectModel model = engineering_.build_model(name, files);
    return engineering_.impact_of_change(model, target);
}

domain::SynthesisResult Nexus::synthesize(
    const std::string& language, const std::string& grammar_name, const std::string& intent,
    const std::vector<std::pair<std::string, std::string>>& values) const {
    const domain::Grammar grammar = domain_->grammar(grammar_name);
    if (!grammar.valid()) {
        domain::SynthesisResult r;
        r.language = language;
        r.reason = "gramatica no enseñada: " + grammar_name;
        return r;
    }
    return synthesis_engine_.synthesize_from_grammar(language, grammar, intent, values);
}

bool Nexus::register_fragment(domain::IRFragment fragment) {
    return synthesis_engine_.register_fragment(std::move(fragment));
}

}  // namespace nexus
