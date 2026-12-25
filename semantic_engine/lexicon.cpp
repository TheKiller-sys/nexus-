#include "semantic_engine/lexicon.hpp"

#include <algorithm>
#include <sstream>

namespace nexus {

const char* to_string(PartOfSpeech pos) noexcept {
    switch (pos) {
        case PartOfSpeech::Unknown: return "unknown";
        case PartOfSpeech::Noun: return "noun";
        case PartOfSpeech::Verb: return "verb";
        case PartOfSpeech::Adjective: return "adj";
        case PartOfSpeech::Adverb: return "adv";
        case PartOfSpeech::Determiner: return "det";
        case PartOfSpeech::Preposition: return "prep";
        case PartOfSpeech::Conjunction: return "conj";
        case PartOfSpeech::Pronoun: return "pron";
        case PartOfSpeech::Number: return "num";
        case PartOfSpeech::Punctuation: return "punct";
    }
    return "unknown";
}

namespace {

bool ends_with(const std::string& s, const std::string& suffix) {
    if (s.size() < suffix.size()) return false;
    return s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

}  // namespace

Lexicon::Lexicon() {
    seed_closed_class();
    seed_common();
}

void Lexicon::seed_closed_class() {
    auto add = [this](const char* word, PartOfSpeech pos, std::vector<std::string> features = {},
                      const char* lemma = nullptr) {
        LexEntry e;
        e.lemma = lemma ? std::string(lemma) : std::string(word);
        e.pos = pos;
        e.features = std::move(features);
        entries_[word] = std::move(e);
    };

    for (const char* w : {"el", "la", "los", "las", "un", "una", "unos", "unas", "lo"}) {
        add(w, PartOfSpeech::Determiner);
    }
    for (const char* w : {"de", "en", "con", "por", "para", "sin", "sobre", "bajo", "entre",
                          "hacia", "desde", "hasta", "contra", "según", "durante"}) {
        add(w, PartOfSpeech::Preposition);
    }
    for (const char* w : {"y", "e", "o", "u", "pero", "sino", "porque", "aunque", "mientras",
                          "que", "si"}) {
        add(w, PartOfSpeech::Conjunction);
    }
    for (const char* w : {"yo", "tu", "él", "ella", "nosotros", "vosotros", "ellos", "ellas",
                          "me", "te", "se", "nos", "os", "le", "les", "esto", "eso", "aquello",
                          "este", "ese", "aquel", "algo", "nada", "alguien", "nadie"}) {
        add(w, PartOfSpeech::Pronoun);
    }
    for (const char* w : {"no", "nunca", "jamás", "ningún", "ninguna", "tampoco", "ni"}) {
        add(w, PartOfSpeech::Adverb, {"negation"});
    }
    for (const char* w : {"muy", "más", "menos", "también", "siempre", "casi", "solo", "sólo",
                          "bien", "mal", "rápido", "lento", "aquí", "allí", "ahora", "antes",
                          "después", "luego"}) {
        add(w, PartOfSpeech::Adverb);
    }
    for (const char* w : {"qué", "quién", "quiénes", "cómo", "cuándo", "dónde", "cuál", "cuáles",
                          "cuánto", "cuántos", "por qué"}) {
        add(w, PartOfSpeech::Pronoun, {"question"});
    }
    // Copulas: the lemma must be the infinitive so downstream code can test
    // `lemma == "ser"` regardless of the surface form.
    for (const char* w : {"es", "son", "era", "eran", "fue", "fueron", "sido", "sea", "sean"}) {
        add(w, PartOfSpeech::Verb, {"copula"}, "ser");
    }
    add("ser", PartOfSpeech::Verb, {"copula"}, "ser");
    for (const char* w : {"está", "están", "estaba", "estaban", "estuvo", "estado", "esté"}) {
        add(w, PartOfSpeech::Verb, {"copula"}, "estar");
    }
    add("estar", PartOfSpeech::Verb, {"copula"}, "estar");
    for (const char* w : {"hay", "había", "hubo", "habido", "haya"}) {
        add(w, PartOfSpeech::Verb, {"copula"}, "haber");
    }
    add("haber", PartOfSpeech::Verb, {"copula"}, "haber");
}

void Lexicon::seed_common() {
    auto add = [this](const char* word, PartOfSpeech pos, std::vector<std::string> features = {},
                      const char* lemma = nullptr) {
        LexEntry e;
        e.lemma = lemma ? std::string(lemma) : std::string(word);
        e.pos = pos;
        e.features = std::move(features);
        entries_[word] = std::move(e);
    };

    for (const char* w : {"perro", "gato", "casa", "árbol", "agua", "fuego", "tierra", "aire",
                          "persona", "hombre", "mujer", "niño", "ciudad", "país", "animal",
                          "pájaro", "pez", "coche", "libro", "mesa", "silla", "sol", "luna",
                          "estrella", "mar", "montaña", "río", "flor", "comida", "tiempo",
                          "dinero", "trabajo", "idea", "problema", "pregunta", "respuesta"}) {
        add(w, PartOfSpeech::Noun);
    }
    for (const char* w : {"correr", "comer", "beber", "vivir", "morir", "crecer", "caer", "subir",
                          "bajar", "abrir", "cerrar", "romper", "construir", "pensar", "saber",
                          "querer", "poder", "deber", "hacer", "decir", "ver", "oír", "tocar",
                          "sentir", "amar", "odiar", "buscar", "encontrar", "dar", "tomar",
                          "causar", "provocar", "ocasionar", "generar", "producir", "hervir",
                          "dormir", "volver", "llegar", "salir", "entrar", "seguir", "empezar",
                          "terminar", "cambiar", "crear", "usar", "necesitar", "existir",
                          "ocurrir", "suceder", "depender", "pertenecer", "contener", "tener"}) {
        add(w, PartOfSpeech::Verb);
    }

    // Explicit conjugation table for the most common verbs. Without this, a
    // surface form like "corre" falls through to the suffix heuristic and is
    // misclassified as a noun, which breaks root-verb detection.
    struct Conjugation {
        const char* surface;
        const char* lemma;
    };
    static const Conjugation conjugations[] = {
        {"corre", "correr"},   {"corren", "correr"},  {"corria", "correr"},
        {"corrió", "correr"},  {"corriendo", "correr"}, {"corro", "correr"},
        {"come", "comer"},     {"comen", "comer"},    {"comia", "comer"},
        {"comió", "comer"},    {"comiendo", "comer"}, {"como", "comer"},
        {"bebe", "beber"},     {"beben", "beber"},    {"bebió", "beber"},
        {"vive", "vivir"},     {"viven", "vivir"},    {"vivió", "vivir"},
        {"muere", "morir"},    {"mueren", "morir"},   {"murió", "morir"},
        {"crece", "crecer"},   {"crecen", "crecer"},  {"creció", "crecer"},
        {"cae", "caer"},       {"caen", "caer"},      {"cayó", "caer"},
        {"sube", "subir"},     {"suben", "subir"},    {"subió", "subir"},
        {"baja", "bajar"},     {"bajan", "bajar"},    {"bajó", "bajar"},
        {"abre", "abrir"},     {"abren", "abrir"},    {"abrió", "abrir"},
        {"cierra", "cerrar"},  {"cierran", "cerrar"}, {"cerró", "cerrar"},
        {"rompe", "romper"},   {"rompen", "romper"},  {"rompió", "romper"},
        {"construye", "construir"}, {"construyen", "construir"},
        {"piensa", "pensar"},  {"piensan", "pensar"}, {"pensó", "pensar"},
        {"sabe", "saber"},     {"saben", "saber"},    {"supo", "saber"},
        {"quiere", "querer"},  {"quieren", "querer"}, {"quiso", "querer"},
        {"puede", "poder"},    {"pueden", "poder"},   {"pudo", "poder"},
        {"debe", "deber"},     {"deben", "deber"},    {"debió", "deber"},
        {"hace", "hacer"},     {"hacen", "hacer"},    {"hizo", "hacer"},
        {"dice", "decir"},     {"dicen", "decir"},    {"dijo", "decir"},
        {"ve", "ver"},         {"ven", "ver"},        {"vio", "ver"},
        {"oye", "oír"},        {"oyen", "oír"},       {"oyó", "oír"},
        {"toca", "tocar"},     {"tocan", "tocar"},    {"tocó", "tocar"},
        {"siente", "sentir"},  {"sienten", "sentir"}, {"sintió", "sentir"},
        {"ama", "amar"},       {"aman", "amar"},      {"amó", "amar"},
        {"odia", "odiar"},     {"odian", "odiar"},    {"odió", "odiar"},
        {"busca", "buscar"},   {"buscan", "buscar"},  {"buscó", "buscar"},
        {"encuentra", "encontrar"}, {"encuentran", "encontrar"},
        {"da", "dar"},         {"dan", "dar"},        {"dio", "dar"},
        {"toma", "tomar"},     {"toman", "tomar"},    {"tomó", "tomar"},
        {"causa", "causar"},   {"causan", "causar"},  {"causó", "causar"},
        {"provoca", "provocar"}, {"provocan", "provocar"}, {"provocó", "provocar"},
        {"genera", "generar"}, {"generan", "generar"}, {"generó", "generar"},
        {"produce", "producir"}, {"producen", "producir"}, {"produjo", "producir"},
        {"hierve", "hervir"},  {"hierven", "hervir"}, {"hirvió", "hervir"},
        {"duerme", "dormir"},  {"duermen", "dormir"}, {"durmió", "dormir"},
        {"vuelve", "volver"},  {"vuelven", "volver"}, {"volvió", "volver"},
        {"llega", "llegar"},   {"llegan", "llegar"},  {"llegó", "llegar"},
        {"sale", "salir"},     {"salen", "salir"},    {"salió", "salir"},
        {"entra", "entrar"},   {"entran", "entrar"},  {"entró", "entrar"},
        {"sigue", "seguir"},   {"siguen", "seguir"},  {"siguió", "seguir"},
        {"empieza", "empezar"}, {"empiezan", "empezar"}, {"empezó", "empezar"},
        {"termina", "terminar"}, {"terminan", "terminar"}, {"terminó", "terminar"},
        {"cambia", "cambiar"}, {"cambian", "cambiar"}, {"cambió", "cambiar"},
        {"crea", "crear"},     {"crean", "crear"},    {"creó", "crear"},
        {"usa", "usar"},       {"usan", "usar"},      {"usó", "usar"},
        {"necesita", "necesitar"}, {"necesitan", "necesitar"},
        {"existe", "existir"}, {"existen", "existir"}, {"existió", "existir"},
        {"ocurre", "ocurrir"}, {"ocurren", "ocurrir"}, {"ocurrió", "ocurrir"},
        {"sucede", "suceder"}, {"suceden", "suceder"}, {"sucedió", "suceder"},
        {"depende", "depender"}, {"dependen", "depender"},
        {"pertenece", "pertenecer"}, {"pertenecen", "pertenecer"},
        {"contiene", "contener"}, {"contienen", "contener"},
        {"tiene", "tener"},    {"tienen", "tener"},   {"tuvo", "tener"},
        {"bombea", "bombear"}, {"bombean", "bombear"},
        {"impulsa", "impulsar"}, {"impulsan", "impulsar"},
    };
    for (const auto& c : conjugations) {
        add(c.surface, PartOfSpeech::Verb, {}, c.lemma);
    }
    for (const char* w : {"rojo", "azul", "verde", "grande", "pequeño", "alto", "bajo", "rápido",
                          "lento", "caliente", "frío", "nuevo", "viejo", "bueno", "malo",
                          "fuerte", "débil", "pesado", "ligero", "duro", "blando"}) {
        add(w, PartOfSpeech::Adjective);
    }
}

LexEntry Lexicon::lookup(const std::string& lower) const {
    auto it = entries_.find(lower);
    if (it != entries_.end()) return it->second;

    LexEntry inferred;
    inferred.lemma = lower;
    inferred.pos = PartOfSpeech::Noun;

    if (ends_with(lower, "mente")) {
        inferred.pos = PartOfSpeech::Adverb;
    } else if (ends_with(lower, "ando") || ends_with(lower, "iendo") ||
               ends_with(lower, "ado") || ends_with(lower, "ido") ||
               ends_with(lower, "ar") || ends_with(lower, "er") || ends_with(lower, "ir")) {
        inferred.pos = PartOfSpeech::Verb;
        inferred.lemma = lemmatize_verb(lower);
    } else if (ends_with(lower, "oso") || ends_with(lower, "osa") ||
               ends_with(lower, "able") || ends_with(lower, "ible") ||
               ends_with(lower, "ico") || ends_with(lower, "ica")) {
        inferred.pos = PartOfSpeech::Adjective;
    } else if (ends_with(lower, "cion") || ends_with(lower, "ción") ||
               ends_with(lower, "dad") || ends_with(lower, "ez") ||
               ends_with(lower, "ura")) {
        inferred.pos = PartOfSpeech::Noun;
    } else if (ends_with(lower, "s") && lower.size() > 3) {
        inferred.pos = PartOfSpeech::Noun;
        inferred.features.push_back("plural");
        inferred.lemma = lemmatize_noun(lower);
    }
    return inferred;
}

void Lexicon::add(std::string lower, LexEntry entry) {
    entries_[std::move(lower)] = std::move(entry);
}

bool Lexicon::learn_word(const std::string& lower, PartOfSpeech pos, double confidence_boost) {
    if (lower.empty()) return false;
    auto it = entries_.find(lower);
    if (it != entries_.end()) {
        // Seeds are immutable: once a word is part of the closed class or the
        // common vocabulary it must not be reclassified by runtime input.
        if (!it->second.learned) return false;
        it->second.frequency = std::min(1.0, it->second.frequency + confidence_boost);
        // A reinforced word that keeps appearing in the same role becomes more
        // confident; if the new POS disagrees the entry keeps its original POS
        // but loses frequency mass (evidence of instability).
        if (it->second.pos != pos) {
            it->second.frequency = std::max(0.0, it->second.frequency - confidence_boost * 0.5);
        }
        return false;
    }
    LexEntry e;
    e.lemma = lower;
    e.pos = pos;
    e.frequency = std::clamp(confidence_boost, 0.0, 1.0);
    e.learned = true;
    entries_[lower] = std::move(e);
    return true;
}

std::string Lexicon::serialize_learned() const {
    std::ostringstream out;
    std::size_t count = 0;
    for (const auto& [word, entry] : entries_) {
        if (entry.learned) ++count;
    }
    out << count << "\n";
    for (const auto& [word, entry] : entries_) {
        if (!entry.learned) continue;
        out << word << "|" << to_string(entry.pos) << "|" << entry.frequency << "\n";
    }
    return out.str();
}

void Lexicon::deserialize_learned(const std::string& blob) {
    std::istringstream in(blob);
    std::string line;
    if (!std::getline(in, line)) return;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream ls(line);
        std::string word, posStr, freqStr;
        if (!std::getline(ls, word, '|')) continue;
        if (!std::getline(ls, posStr, '|')) continue;
        if (!std::getline(ls, freqStr, '|')) continue;
        if (word.empty()) continue;
        PartOfSpeech pos = PartOfSpeech::Unknown;
        for (int i = 0; i <= static_cast<int>(PartOfSpeech::Punctuation); ++i) {
            auto candidate = static_cast<PartOfSpeech>(i);
            if (posStr == to_string(candidate)) { pos = candidate; break; }
        }
        double freq = 0.3;
        try { freq = std::stod(freqStr); } catch (...) { continue; }
        auto it = entries_.find(word);
        if (it != entries_.end()) {
            // Never override a seed.
            if (!it->second.learned) continue;
        }
        LexEntry e;
        e.lemma = word;
        e.pos = pos;
        e.frequency = std::clamp(freq, 0.0, 1.0);
        e.learned = true;
        entries_[word] = std::move(e);
    }
}

std::size_t Lexicon::learned_size() const noexcept {
    std::size_t n = 0;
    for (const auto& [word, entry] : entries_) {
        if (entry.learned) ++n;
    }
    return n;
}

bool Lexicon::is_stopword(const std::string& lower) const {
    auto it = entries_.find(lower);
    if (it == entries_.end()) return false;
    switch (it->second.pos) {
        case PartOfSpeech::Determiner:
        case PartOfSpeech::Preposition:
        case PartOfSpeech::Conjunction:
        case PartOfSpeech::Pronoun:
            return true;
        default:
            return false;
    }
}

bool Lexicon::is_negation(const std::string& lower) const {
    auto it = entries_.find(lower);
    if (it == entries_.end()) return false;
    return std::find(it->second.features.begin(), it->second.features.end(), "negation") !=
           it->second.features.end();
}

bool Lexicon::is_question_word(const std::string& lower) const {
    auto it = entries_.find(lower);
    if (it == entries_.end()) return false;
    return std::find(it->second.features.begin(), it->second.features.end(), "question") !=
           it->second.features.end();
}

std::string Lexicon::lemmatize_verb(const std::string& lower) const {
    if (ends_with(lower, "ando")) return lower.substr(0, lower.size() - 4) + "ar";
    if (ends_with(lower, "iendo")) return lower.substr(0, lower.size() - 5) + "er";
    if (ends_with(lower, "ado")) return lower.substr(0, lower.size() - 3) + "ar";
    if (ends_with(lower, "ido")) return lower.substr(0, lower.size() - 3) + "er";
    if (ends_with(lower, "aron") || ends_with(lower, "aba")) return lower.substr(0, lower.size() - 3) + "ar";
    if (ends_with(lower, "ieron") || ends_with(lower, "ía")) return lower.substr(0, lower.size() - 4) + "er";
    return lower;
}

std::string Lexicon::lemmatize_noun(const std::string& lower) const {
    if (ends_with(lower, "es") && lower.size() > 4) return lower.substr(0, lower.size() - 2);
    if (ends_with(lower, "s") && lower.size() > 3) return lower.substr(0, lower.size() - 1);
    return lower;
}

}  // namespace nexus
