#include "semantic_engine/semantic_engine.hpp"

#include "infrastructure/log.hpp"

#include <algorithm>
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

    // Agent.
    if (auto subjIdx = parsed.first_child(parsed.root, "nsubj")) {
        const auto& subj = parsed.nodes[static_cast<std::size_t>(*subjIdx)];
        frame.agent = ensure_concept(subj.lemma, ConceptKind::Entity);
    }

    // Patient.
    if (auto objIdx = parsed.first_child(parsed.root, "dobj")) {
        const auto& obj = parsed.nodes[static_cast<std::size_t>(*objIdx)];
        frame.patient = ensure_concept(obj.lemma, ConceptKind::Entity);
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
    for (std::size_t i = 0; i < parsed.nodes.size(); ++i) {
        const auto& n = parsed.nodes[i];
        if (n.deprel != "amod" || n.head < 0) continue;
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

    // Track unresolved surface forms: nouns not in the lexicon.
    for (const auto& n : parsed.nodes) {
        if (n.pos != PartOfSpeech::Noun) continue;
        if (lexicon_.lookup(n.lemma).pos == PartOfSpeech::Unknown) {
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
    // previous frame's agent. This is what lets "y el agua?" work.
    if (!frame.agent && !frame.entities.empty() && previous_->agent) {
        frame.agent = previous_->agent;
    }
    if (frame.entities.empty() && frame.agent) {
        frame.entities.push_back(*frame.agent);
    }

    // Carry over entities mentioned earlier when the current frame is a
    // follow-up question about them.
    if (frame.intent == Intent::Question || frame.intent == Intent::CausalQuery) {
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
    associate_with_knowledge(frame);
    previous_ = frame;
    log_info("semantic_engine", "interpretado: " + frame.to_string());
    return frame;
}

std::vector<SemanticFrame> SemanticEngine::interpret_text(const std::string& text) {
    std::vector<SemanticFrame> frames;
    for (const auto& sentence : split_sentences(text)) {
        frames.push_back(interpret(sentence));
    }
    return frames;
}

}  // namespace nexus
