#include "semantic_engine/semantic_engine.hpp"

#include "infrastructure/log.hpp"

#include <algorithm>
#include <charconv>
#include <unordered_set>

namespace nexus {

std::string SemanticFrame::to_string() const {
    std::string out = "Frame(intent=";
    out += nexus::to_string(intent);
    out += ", conf=";
    out += std::to_string(static_cast<int>(intentConfidence * 100));
    out += "%, entities=";
    out += std::to_string(entities.size());
    out += ", relations=";
    out += std::to_string(relations.size());
    if (negated) out += ", negated";
    out += ")";
    return out;
}

SemanticEngine::SemanticEngine(AtomStore& store, Config config)
    : store_(store), config_(std::move(config)), parser_(lexicon_) {}

ConceptKind SemanticEngine::infer_kind(PartOfSpeech pos) const {
    switch (pos) {
        case PartOfSpeech::Noun: return ConceptKind::Entity;
        case PartOfSpeech::Verb: return ConceptKind::Action;
        case PartOfSpeech::Adjective: return ConceptKind::Property;
        case PartOfSpeech::Adverb: return ConceptKind::Property;
        case PartOfSpeech::Number: return ConceptKind::Quantity;
        default: return ConceptKind::Entity;
    }
}

ConceptId SemanticEngine::ensure_concept(const std::string& surface, ConceptKind kind) {
    const std::string canon = canonicalize(surface);
    if (canon.empty()) return ConceptId{};

    if (const Concept* existing = store_.find_by_canonical(canon)) {
        return existing->id();
    }

    Concept c = Concept::create(surface, kind, Provenance::user("semantic_engine:ensure"));
    c.set_canonical(canon);
    // Seed a feature from the concept's own lexical shape so similarity is not
    // degenerate for brand-new concepts.
    c.add_feature("lex:" + canon, 1.0);
    c.add_feature("kind:" + std::string(nexus::to_string(kind)), 0.4);
    auto [id, created] = store_.add_or_merge(std::move(c),
                                             config_.get_double("atoms.duplicate_threshold", 0.92));
    if (created) {
        log_debug("semantic_engine", "concepto creado: " + canon);
    }
    return id;
}

SemanticFrame SemanticEngine::build_frame(const std::string& sentence) {
    SemanticFrame frame;
    frame.source = sentence;
    frame.provenance = Provenance::user("semantic_engine:interpret");

    // Partition detection runs before the parser so the Opposite edges exist
    // in the store even when the sentence structure is beyond the shallow
    // parser (coordinations like "A, B o C" are not handled by the parser).
    register_partition(sentence);

    const ParsedSentence parsed = parser_.parse(sentence);

    const auto intent = classifier_.classify(sentence, parsed);
    frame.intent = intent.intent;
    frame.intentConfidence = intent.confidence;

    // Entities.
    const auto mentions = extractor_.extract(sentence, parsed);
    std::unordered_set<std::uint64_t> seen;
    for (const auto& m : mentions) {
        const ConceptId id = ensure_concept(m.surface, ConceptKind::Entity);
        if (!id.valid()) continue;
        if (seen.insert(id.value()).second) {
            frame.entities.push_back(id);
        }
    }

    if (parsed.root < 0) {
        frame.ambiguity = 0.5;
        return frame;
    }

    const auto& root = parsed.nodes[static_cast<std::size_t>(parsed.root)];
    frame.negated = root.negated;
    for (const auto& n : parsed.nodes) {
        if (n.negated) frame.negated = true;
    }

    // Predicate concept from the root verb.
    if (root.pos == PartOfSpeech::Verb) {
        frame.predicate = ensure_concept(root.lemma, ConceptKind::Action);
    }

    // Resuelve un nodo del parse a la mencion fusionada que lo CUBRE.
    // "visor de imagenes" produce una mencion con tokenIndex=1 y tokenSpan=3;
    // si el sujeto esta en el nodo 3 ("imagenes"), esa mencion lo cubre y es
    // la que queremos, no el lema suelto del nodo.
    auto mention_at = [&mentions](std::size_t nodeIdx) -> const EntityMention* {
        const EntityMention* best = nullptr;
        for (const auto& m : mentions) {
            if (nodeIdx >= m.tokenIndex && nodeIdx < m.tokenIndex + m.tokenSpan) {
                if (!best || m.tokenSpan > best->tokenSpan) best = &m;
            }
        }
        return best;
    };

    // Agent.
    if (auto subjIdx = parsed.first_child(parsed.root, "nsubj")) {
        const std::size_t idx = static_cast<std::size_t>(*subjIdx);
        const EntityMention* m = mention_at(idx);
        const std::string name = m ? m->surface : parsed.nodes[idx].lemma;
        frame.agent = ensure_concept(name, ConceptKind::Entity);
    }

    // Patient.
    if (auto objIdx = parsed.first_child(parsed.root, "dobj")) {
        const std::size_t idx = static_cast<std::size_t>(*objIdx);
        const EntityMention* m = mention_at(idx);
        std::string name = m ? m->surface : parsed.nodes[idx].lemma;
        // Copula + adjective/noun bigram: "un animal es un ser vivo" parses as
        // root=es, dobj=vivo, with "ser" hanging as a `dep` right before it.
        // The patient must be the fused nominal "ser vivo", not the bare "vivo".
        // Look BACKWARD from the dobj for an immediately preceding "ser" verb.
        if (idx > 0) {
            const auto& prev = parsed.nodes[idx - 1];
            const bool copula_adj =
                prev.pos == PartOfSpeech::Verb && prev.lemma == "ser" &&
                parsed.nodes[idx].pos == PartOfSpeech::Noun;
            if (copula_adj) {
                name = prev.text + " " + parsed.nodes[idx].text;
            }
        }
        frame.patient = ensure_concept(name, ConceptKind::Entity);
    }


    // Relations asserted by the sentence.
    auto add_relation = [&](ConceptId from, ConceptId to, RelationKind kind,
                            const std::string& label) {
        if (!from.valid() || !to.valid() || from == to) return;
        Relation r = Relation::create(from, to, kind, frame.provenance);
        r.set_label(label);
        r.confidence() = Confidence::from_evidence(1.0, 0.0);
        Relation& stored = store_.add(std::move(r));
        frame.relations.push_back(stored.id());
    };

    // Definitional pattern: X es (un) Y  ->  X is_a Y
    if (root.pos == PartOfSpeech::Verb && root.lemma == "ser" && frame.agent &&
        frame.patient) {
        add_relation(*frame.agent, *frame.patient, RelationKind::IsA, "ser");
    }

    // Adjective modifiers: subject amod -> property relation.
    if (frame.agent) {
        for (auto childIdx : parsed.children_of(parsed.root)) {
            const auto& child = parsed.nodes[static_cast<std::size_t>(childIdx)];
            if (child.deprel == "dobj" && child.pos == PartOfSpeech::Adjective) {
                const ConceptId prop = ensure_concept(child.lemma, ConceptKind::Property);
                add_relation(*frame.agent, prop, RelationKind::Property, "amod");
            }
        }
    }

    // Adjective attached to a noun anywhere -> property relation.
    // Skip adjectives that are the tail of a known copula bigram ("vivo" in
    // "ser vivo"): the sentence asserts "animal IsA ser vivo", not
    // "animal Property vivo". The check is deliberately narrow — only the
    // known bigrams, not every "ser + adjective", so that "el cielo es azul"
    // still records "cielo Property azul" and contradictions keep working.
    static const std::unordered_set<std::string> copula_bigrams = {
        "ser vivo", "ser humano", "ser animado", "ser consciente",
    };
    for (std::size_t i = 0; i < parsed.nodes.size(); ++i) {
        const auto& n = parsed.nodes[i];
        if (n.deprel != "amod" || n.head < 0) continue;
        if (i > 0) {
            const auto& prev = parsed.nodes[i - 1];
            if (prev.pos == PartOfSpeech::Verb && prev.lemma == "ser" &&
                copula_bigrams.count(canonicalize(prev.text + " " + n.text)) > 0) {
                continue;
            }
        }
        const auto& head = parsed.nodes[static_cast<std::size_t>(n.head)];
        const ConceptId subj = ensure_concept(head.lemma, ConceptKind::Entity);
        const ConceptId prop = ensure_concept(n.lemma, ConceptKind::Property);
        add_relation(subj, prop, RelationKind::Property, "amod");
    }

    // Causal cue: "provoca", "causa", "hace que" -> Cause relation.
    if (root.pos == PartOfSpeech::Verb && frame.agent && frame.patient) {
        static const std::unordered_set<std::string> causal = {"causar", "provocar", "ocasionar",
                                                               "generar", "producir"};
        if (causal.count(root.lemma)) {
            add_relation(*frame.agent, *frame.patient, RelationKind::Cause, root.lemma);
        }
    }

    // General transitive verb: agent + verb + patient with a verb that is not
    // a copula and not a causal cue. The sentence asserts *something* holds
    // between the two concepts; we record it as an Associated relation labelled
    // with the verb lemma. This keeps the fact ("el corazon bombea sangre")
    // without inventing a stronger semantic kind we cannot justify.
    if (root.pos == PartOfSpeech::Verb && frame.agent && frame.patient &&
        root.lemma != "ser" && root.lemma != "estar") {
        static const std::unordered_set<std::string> causal = {"causar", "provocar", "ocasionar",
                                                               "generar", "producir"};
        if (!causal.count(root.lemma)) {
            add_relation(*frame.agent, *frame.patient, RelationKind::Associated, root.lemma);
        }
    }

    // Prepositional attachments become labelled relations.
    for (std::size_t i = 0; i < parsed.nodes.size(); ++i) {
        const auto& n = parsed.nodes[i];
        if (n.deprel != "pobj" || n.head < 0) continue;
        const auto& prep = parsed.nodes[static_cast<std::size_t>(n.head)];
        const ConceptId obj = ensure_concept(n.lemma, ConceptKind::Entity);
        ConceptId from = frame.agent ? *frame.agent : ConceptId{};
        if (frame.patient) from = *frame.patient;
        if (!from.valid()) continue;
        RelationKind kind = RelationKind::Associated;
        if (prep.lemma == "en" || prep.lemma == "sobre" || prep.lemma == "bajo") {
            kind = RelationKind::Spatial;
        } else if (prep.lemma == "antes" || prep.lemma == "despues") {
            kind = RelationKind::Temporal;
        }
        add_relation(from, obj, kind, prep.lemma);
    }

    // Track unresolved surface forms: words the lexicon does not actually
    // contain. lookup() always infers a plausible POS, so it cannot be used to
    // detect ignorance; contains() answers that question directly.
    for (const auto& n : parsed.nodes) {
        if (n.pos != PartOfSpeech::Noun && n.pos != PartOfSpeech::Verb) continue;
        if (!lexicon_.contains(n.lemma)) {
            frame.unresolved.push_back(n.lemma);
        }
    }

    ambiguity_ = measure_ambiguity(parsed, frame);
    frame.ambiguity = ambiguity_.score;
    return frame;
}

AmbiguityReport SemanticEngine::measure_ambiguity(const ParsedSentence& parsed,
                                                  const SemanticFrame& frame) const {
    AmbiguityReport report;
    const double threshold = config_.get_double("semantic.ambiguity_threshold", 0.6);

    // Multiple nouns with no clear subject/object assignment.
    int nouns = 0;
    for (const auto& n : parsed.nodes) {
        if (n.pos == PartOfSpeech::Noun) ++nouns;
    }
    if (nouns >= 3 && !frame.patient) {
        report.score += 0.25;
        report.reasons.push_back("múltiples nominales sin objeto claro");
    }

    // Unknown words.
    if (!frame.unresolved.empty()) {
        report.score += std::min(0.4, 0.1 * static_cast<double>(frame.unresolved.size()));
        report.reasons.push_back("palabras desconocidas: " + std::to_string(frame.unresolved.size()));
    }

    // No verb: hard to determine the assertion.
    bool hasVerb = false;
    for (const auto& n : parsed.nodes) {
        if (n.pos == PartOfSpeech::Verb) {
            hasVerb = true;
            break;
        }
    }
    if (!hasVerb && parsed.nodes.size() > 2) {
        report.score += 0.3;
        report.reasons.push_back("sin verbo principal");
    }

    // Unresolved pronouns.
    if (!pending_pronouns_.empty()) {
        report.score += 0.2;
        report.reasons.push_back("pronombres sin antecedente");
    }

    report.score = std::clamp(report.score, 0.0, 1.0);
    if (report.score >= threshold) {
        log_debug("semantic_engine", "ambigüedad alta: " + std::to_string(report.score));
    }
    return report;
}

void SemanticEngine::resolve_references(SemanticFrame& frame) {
    if (!previous_) return;

    // A frame with no entities of its own is purely anaphoric: it points at the
    // previous turn. Flag it and inherit the agent, but keep the flag so callers
    // (LanguageEngine::refers_to_previous) can tell "the dog eats meat" from
    // "and that?".
    const bool ownContent = !frame.entities.empty() || frame.predicate.has_value();
    if (!ownContent) {
        frame.anaphoric = true;
    }

    // Simple recency-based resolution: a frame with no agent inherits the
    // previous frame's agent. This lets "y el agua?" and "si llueve, que
    // pasara?" work: those turns name a condition or an entity but rely on the
    // previous turn for the causal subject.
    //
    // A definitional question ("que es un xilofono") is different: it names the
    // concept it asks about, and borrowing the previous agent would turn the
    // question into a false assertion about that previous concept. So the
    // inheritance only fires when the frame does not already name its own
    // subject, or when the intent is predictive/causal.
    const bool definitionalQuestion =
        (frame.intent == Intent::Question || frame.intent == Intent::Definition) &&
        !frame.entities.empty();
    if (!frame.agent && previous_->agent && !definitionalQuestion) {
        frame.agent = previous_->agent;
    }
    if (frame.entities.empty() && frame.agent) {
        frame.entities.push_back(*frame.agent);
    }

    // Carry over entities mentioned earlier only when the current frame names
    // nothing of its own. A question that already mentions a concept is about
    // that concept; pulling in the previous turn's entities would answer a
    // different question.
    if (frame.entities.empty() &&
        (frame.intent == Intent::Question || frame.intent == Intent::CausalQuery)) {
        for (auto id : previous_->entities) {
            if (std::find(frame.entities.begin(), frame.entities.end(), id) ==
                frame.entities.end()) {
                frame.entities.push_back(id);
            }
        }
    }
    pending_pronouns_.clear();
}

void SemanticEngine::associate_with_knowledge(SemanticFrame& frame) {
    // For each entity, pull its immediate neighbourhood and record an
    // association relation so the memory engine can later retrieve context.
    for (auto id : frame.entities) {
        const auto neigh = store_.neighbours(id, 1, 8);
        for (auto other : neigh) {
            if (other == id) continue;
            bool exists = false;
            for (auto rid : store_.edges_between(id, other)) {
                const Relation* r = store_.find(rid);
                if (r && r->kind() == RelationKind::Associated) {
                    exists = true;
                    break;
                }
            }
            if (exists) continue;
            Relation r = Relation::create(id, other, RelationKind::Associated,
                                          Provenance::inference("semantic_engine:associate"));
            r.confidence() = Confidence::from_evidence(0.5, 0.5);
            store_.add(std::move(r));
        }
    }
}

SemanticFrame SemanticEngine::interpret(const std::string& text) {
    SemanticFrame frame = build_frame(text);
    resolve_references(frame);

    // Negotiated intent: extract what the user actually asked for, then work
    // out whether there is enough information to act on it.
    extract_constraints(frame, text);
    assess_completeness(frame);
    if (frame.completeness < 0.5) {
        propose_interpretations(frame);
        if (auto preferred = preferred_interpretation(text)) {
            if (*preferred < frame.interpretations.size()) {
                // A previous correction wins: promote that reading to the top.
                auto chosen = frame.interpretations[*preferred];
                chosen.plausibility = 0.95;
                frame.interpretations.erase(frame.interpretations.begin() +
                                            static_cast<std::ptrdiff_t>(*preferred));
                frame.interpretations.insert(frame.interpretations.begin(), chosen);
            }
        }
    }

    associate_with_knowledge(frame);
    previous_ = frame;
    log_info("semantic_engine", "interpretado: " + frame.to_string());
    return frame;
}

// ---------------------------------------------------------------------------
// Negotiated intent (block A)
// ---------------------------------------------------------------------------

void SemanticEngine::extract_constraints(SemanticFrame& frame, const std::string& sentence) const {
    // Constraint cues: an explicit restriction the user placed on the solution.
    static const char* constraintCues[] = {"sin ", "excepto ", "salvo ", "maximo ",
                                           "máximo ", "minimo ", "mínimo ", "solo ",
                                           "sólo ", "nunca ", "no puedo ", "no quiero ",
                                           "evita ", "evitar "};
    // Objective cues: what the user wants to reach.
    static const char* objectiveCues[] = {"quiero ", "necesito ", "busco ", "haz que ",
                                          "hazme ", "consigue ", "logra ", "que funcione",
                                          "que sea ", "objetivo ", "meta "};

    const std::string lower = canonicalize(sentence);
    auto collect = [&](const char* cue, std::vector<std::string>& sink) {
        const std::size_t at = lower.find(cue);
        if (at == std::string::npos) return;
        std::size_t begin = at + std::char_traits<char>::length(cue);
        std::size_t end = lower.find_first_of(".,;!?", begin);
        if (end == std::string::npos) end = lower.size();
        if (end <= begin) return;
        std::string fragment = sentence.substr(begin, end - begin);
        // Trim leading/trailing spaces.
        const auto first = fragment.find_first_not_of(" \t");
        if (first == std::string::npos) return;
        const auto last = fragment.find_last_not_of(" \t");
        fragment = fragment.substr(first, last - first + 1);
        if (fragment.empty()) return;
        if (std::find(sink.begin(), sink.end(), fragment) == sink.end()) {
            sink.push_back(fragment);
        }
    };

    for (const char* cue : constraintCues) collect(cue, frame.constraints);
    for (const char* cue : objectiveCues) collect(cue, frame.objectives);
}

void SemanticEngine::assess_completeness(SemanticFrame& frame) const {
    frame.missing.clear();
    double score = 1.0;

    // Assertions and definitions only need a predicate and both arguments.
    const bool needsRoles = frame.intent == Intent::Assertion ||
                            frame.intent == Intent::Definition ||
                            frame.intent == Intent::Question;

    if (needsRoles) {
        if (!frame.predicate) {
            score -= 0.35;
            frame.missing.push_back("qué acción o relación se afirma");
        }
        if (!frame.agent) {
            score -= 0.25;
            frame.missing.push_back("de qué o de quién se habla");
        }
        if (!frame.patient && frame.predicate) {
            score -= 0.15;
            frame.missing.push_back("sobre qué recae la acción");
        }
    }

    // A request with no stated objective is not actionable.
    if (frame.intent == Intent::Command && frame.objectives.empty()) {
        score -= 0.3;
        frame.missing.push_back("qué resultado concreto quieres");
    }

    // Unresolved surface forms mean we may be reading the sentence wrong.
    if (!frame.unresolved.empty()) {
        score -= std::min(0.3, 0.1 * static_cast<double>(frame.unresolved.size()));
        frame.missing.push_back("el significado de: " + frame.unresolved.front());
    }

    // Anaphora with no antecedent: we cannot tell what "eso" refers to.
    if (frame.anaphoric && !frame.agent && frame.entities.empty()) {
        score -= 0.4;
        frame.missing.push_back("a qué te refieres con la referencia anterior");
    }

    frame.completeness = std::clamp(score, 0.0, 1.0);
}

void SemanticEngine::propose_interpretations(SemanticFrame& frame) const {
    frame.interpretations.clear();

    auto add = [&](std::string reading, double plausibility, std::vector<std::string> assumes) {
        Interpretation it;
        it.reading = std::move(reading);
        it.plausibility = plausibility;
        it.assumes = std::move(assumes);
        frame.interpretations.push_back(std::move(it));
    };

    // Reading 1: the literal one, restated with whatever we did resolve.
    if (!frame.missing.empty()) {
        std::string literal = "tomas literal lo que dijiste";
        if (!frame.objectives.empty()) literal += ", con el objetivo: " + frame.objectives.front();
        add(literal, 0.55, frame.missing);
    }

    // Reading 2: the user is continuing the previous topic.
    if (frame.anaphoric || frame.missing.size() > 1) {
        std::vector<std::string> assumes;
        assumes.push_back("que hablas del tema anterior");
        if (previous_ && !previous_->source.empty()) {
            assumes.push_back("turno previo: \"" + previous_->source + "\"");
        }
        add("continúas el tema anterior", 0.35, assumes);
    }

    // Reading 3: the user wants a clarification, not an action.
    if (frame.intent == Intent::Question || frame.intent == Intent::Command) {
        add("quieres que te pida los datos que faltan", 0.30,
            {"que responda con una pregunta en vez de actuar"});
    }

    // If nothing else applies, offer the generic "no te he entendido" reading.
    if (frame.interpretations.empty()) {
        add("no he entendido la petición", 0.5, frame.missing);
    }

    // Stable ordering: most plausible first.
    std::stable_sort(frame.interpretations.begin(), frame.interpretations.end(),
                     [](const Interpretation& a, const Interpretation& b) {
                         return a.plausibility > b.plausibility;
                     });
}

void SemanticEngine::confirm_interpretation(const std::string& source, std::size_t index) {
    corrections_[canonicalize(source)] = index;
    log_info("semantic_engine", "corrección de intención registrada para: " + source);
}

std::optional<std::size_t> SemanticEngine::preferred_interpretation(
    const std::string& source) const {
    const auto it = corrections_.find(canonicalize(source));
    if (it == corrections_.end()) return std::nullopt;
    return it->second;
}

std::vector<SemanticFrame> SemanticEngine::interpret_text(const std::string& text) {
    std::vector<SemanticFrame> frames;
    for (const auto& sentence : split_sentences(text)) {
        frames.push_back(interpret(sentence));
    }
    return frames;
}

std::size_t SemanticEngine::learn_unresolved(const SemanticFrame& frame) {
    if (frame.unresolved.empty()) return 0;

    // Build the set of surface forms that already have a role in the frame.
    // The role determines the tentative part of speech: agent/patient are
    // noun-like, the predicate is verb-like. Anything else stays Unknown and
    // is not registered: we only learn words we can place syntactically.
    std::vector<std::string> noun_forms;
    std::vector<std::string> verb_forms;
    auto add_form = [this](std::vector<std::string>& bucket, ConceptId id) {
        const Concept* c = store_.find(id);
        if (!c) return;
        bucket.push_back(c->canonical());
        bucket.push_back(c->name());
    };
    if (frame.agent) add_form(noun_forms, *frame.agent);
    if (frame.patient) add_form(noun_forms, *frame.patient);
    if (frame.predicate) add_form(verb_forms, *frame.predicate);

    std::size_t learned = 0;
    for (const auto& token : frame.unresolved) {
        if (token.empty()) continue;
        const std::string lower = strip_accents(token);
        PartOfSpeech pos = PartOfSpeech::Unknown;
        for (const auto& form : noun_forms) {
            if (strip_accents(form) == lower) { pos = PartOfSpeech::Noun; break; }
        }
        if (pos == PartOfSpeech::Unknown) {
            for (const auto& form : verb_forms) {
                if (strip_accents(form) == lower) { pos = PartOfSpeech::Verb; break; }
            }
        }
        if (pos == PartOfSpeech::Unknown) continue;
        if (lexicon_.learn_word(lower, pos, 0.3)) ++learned;
    }
    return learned;
}

// ---------------------------------------------------------------------------
// Partition detection (DEUDA-04, Ruta C)
// ---------------------------------------------------------------------------
//
// "un animal es mamifero, ave, reptil o pez" is evidence that the four listed
// categories are alternatives of the same partition. We register that evidence
// as Opposite edges between every pair of siblings, so a later
// "perro es animal" + "perro es ave" is detected as a formal contradiction by
// AtomStore::detect_contradictions (Type::MutuallyExclusiveCategories).
//
// The detection is deliberately conservative:
//   - it requires the copula "es" / "son" to anchor the enumeration,
//   - it requires at least 2 listed siblings,
//   - it ignores anything that does not match the pattern.
// No knowledge is invented: the Opposite edges only encode what the sentence
// itself asserts (that the listed categories are alternatives).

std::size_t SemanticEngine::register_partition(const std::string& sentence) {
    // Normalize to lower-case for matching; we only need the enumeration.
    std::string s;
    s.reserve(sentence.size());
    for (char ch : sentence) {
        if (ch >= 'A' && ch <= 'Z') s.push_back(static_cast<char>(ch - 'A' + 'a'));
        else s.push_back(ch);
    }

    // Find the copula anchor: " es " or " son ". We take the first one.
    std::size_t anchor = std::string::npos;
    std::size_t anchorLen = 0;
    for (const char* cop : {" es ", " son "}) {
        const std::string copStr(cop);
        const std::size_t p = s.find(copStr);
        if (p != std::string::npos && (anchor == std::string::npos || p < anchor)) {
            anchor = p;
            anchorLen = copStr.size();
        }
    }
    if (anchor == std::string::npos) return 0;

    // Everything after the copula is the enumeration candidate.
    std::string tail = s.substr(anchor + anchorLen);
    // Strip trailing punctuation.
    while (!tail.empty() && (tail.back() == '.' || tail.back() == '?' ||
                             tail.back() == '!' || tail.back() == ';')) {
        tail.pop_back();
    }
    if (tail.empty()) return 0;

    // Split on commas and on the disjunctive/conjunctive connectors " o " / " y ".
    std::vector<std::string> raw;
    std::string current;
    auto flush = [&]() {
        // Trim.
        std::size_t b = 0;
        while (b < current.size() && current[b] == ' ') ++b;
        std::size_t e = current.size();
        while (e > b && current[e - 1] == ' ') --e;
        if (e > b) raw.push_back(current.substr(b, e - b));
        current.clear();
    };
    for (std::size_t i = 0; i < tail.size(); ++i) {
        const char ch = tail[i];
        if (ch == ',') { flush(); continue; }
        if (ch == ' ' && i + 2 < tail.size() &&
            (tail[i + 1] == 'o' || tail[i + 1] == 'y') && tail[i + 2] == ' ') {
            flush();
            i += 2;
            continue;
        }
        current.push_back(ch);
    }
    flush();

    if (raw.size() < 2) return 0;

    // Each sibling must be a simple nominal: letters only (plus internal spaces).
    // Anything with digits or symbols is rejected to avoid registering garbage.
    std::vector<std::string> siblings;
    for (const auto& r : raw) {
        bool ok = !r.empty();
        for (char ch : r) {
            const bool alpha = (ch >= 'a' && ch <= 'z') || ch == ' ';
            if (!alpha) { ok = false; break; }
        }
        if (!ok) continue;
        // Drop articles and stop-words that leak into the tail.
        static const std::unordered_set<std::string> stop = {
            "un", "una", "unos", "unas", "el", "la", "los", "las", "de", "del"};
        std::string trimmed = r;
        // Strip leading article.
        for (const auto& w : stop) {
            if (trimmed.size() > w.size() && trimmed.compare(0, w.size(), w) == 0 &&
                trimmed[w.size()] == ' ') {
                trimmed = trimmed.substr(w.size() + 1);
                break;
            }
        }
        // Strip trailing article/preposition.
        for (const auto& w : stop) {
            if (trimmed.size() > w.size() &&
                trimmed.compare(trimmed.size() - w.size(), w.size(), w) == 0 &&
                trimmed[trimmed.size() - w.size() - 1] == ' ') {
                trimmed = trimmed.substr(0, trimmed.size() - w.size() - 1);
                break;
            }
        }
        if (trimmed.empty()) continue;
        siblings.push_back(std::move(trimmed));
    }

    if (siblings.size() < 2) return 0;

    // Resolve each sibling to a concept (creating it if needed).
    std::vector<ConceptId> ids;
    ids.reserve(siblings.size());
    for (const auto& name : siblings) {
        const ConceptId id = ensure_concept(name, ConceptKind::Entity);
        if (id.valid()) ids.push_back(id);
    }
    if (ids.size() < 2) return 0;

    // Register Opposite between every pair of siblings. Skip pairs that already
    // have an Opposite edge in either direction to keep the store idempotent.
    std::size_t created = 0;
    auto has_opposite = [&](ConceptId a, ConceptId b) -> bool {
        for (auto rid : store_.out_edges(a, RelationKind::Opposite)) {
            const Relation* r = store_.find(rid);
            if (r && r->to() == b) return true;
        }
        return false;
    };
    for (std::size_t i = 0; i < ids.size(); ++i) {
        for (std::size_t j = i + 1; j < ids.size(); ++j) {
            if (ids[i] == ids[j]) continue;
            if (has_opposite(ids[i], ids[j]) || has_opposite(ids[j], ids[i])) continue;
            Relation r = Relation::create(ids[i], ids[j], RelationKind::Opposite,
                                          Provenance::user("semantic_engine:partition"));
            r.set_label("particion");
            r.confidence() = Confidence::from_evidence(1.0, 0.0);
            store_.add(std::move(r));
            ++created;
        }
    }
    return created;
}

}  // namespace nexus
