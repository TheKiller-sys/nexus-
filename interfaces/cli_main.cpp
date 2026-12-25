#include "acquisition/web_cycle.hpp"
#include "core/nexus.hpp"
#include "infrastructure/config.hpp"
#include "infrastructure/log.hpp"
#include "storage/sqlite_store.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

void print_help() {
    std::cout <<
        "NEXUS Alpha — CLI\n"
        "\n"
        "Uso:\n"
        "  nexus_cli [--config <archivo>] [comando]\n"
        "\n"
        "Comandos:\n"
        "  chat                 conversación interactiva (por defecto)\n"
        "  ask <texto>          una sola consulta y sale\n"
        "  learn <texto>        enseña un hecho y sale\n"
        "  discover [n]         ciclo de descubrimiento\n"
        "  health               informe de integridad\n"
        "  evolve               ciclo de evolución\n"
        "  stats                estadísticas de log\n"
        "  save <archivo>       guarda el estado\n"
        "  load <archivo>       carga el estado\n"
        "  impact <concepto>    qué se ve afectado si cambia <concepto>\n"
        "  prereq <concepto>    qué debe cumplirse antes de <concepto>\n"
        "  explain <concepto>   explica el cableado de <concepto>\n"
        "  whatif <c> <v> <q>   contrafactual: si <c> vale <v>, qué pasa con <q>\n"
        "  rootcause <c>        causa raíz de <c>\n"
        "  audit <c1> [c2...]   audita la cadena c1 -> c2 -> ...\n"
        "  teach <c1> [c2...] => <c>   infiere una regla desde ejemplos\n"
        "  rules                lista las reglas aprendidas\n"
        "  combine <a> <b>      materializa la combinación conceptual a+b\n"
        "  transfer <a> <b>     transfiere conocimiento de <a> a <b>\n"
        "  correct <entrada> => <bien> registra una corrección del usuario\n"
        "  ingest <proyecto> <ruta>  ingiere un proyecto como corpus\n"
        "  seed [archivo]       enseña un corpus inicial y lo guarda\n"
        "  patterns [lenguaje]  lista los patrones aprendidos\n"
        "  generate <leng> <intencion>  genera código desde el corpus\n"
        "  diagnose [log]       diagnostica errores de build/typecheck\n"
        "  learn-path <concepto>  orden de aprendizaje\n"
        "  learn-gaps <concepto>  qué falta antes\n"
        "  domain               resumen del conocimiento de dominio\n"
        "  neural <concepto>    vecinos por similitud del sustrato neuronal\n"
        "  sqlite-save [ruta]   persiste todo el estado en SQLite\n"
        "  sqlite-load [ruta]   carga el estado desde SQLite\n"
        "  sqlite-info [ruta]   resumen de tablas de la base SQLite\n"
        "  web-learn <urls>     adquiere y aprende una vez (urls separadas por coma)\n"
        "  web-loop <urls>      adquisición periódica (cada web.interval_minutes)\n"
        "  lm-train <archivo|texto> [--epochs N] [--save ruta]  entrena el modelo de lenguaje\n"
        "  lm-generate <prompt> [--load ruta] [--max N] [--temp X]  genera texto\n"
        "  lm-info              estado del modelo de lenguaje\n"
        "  help                 esta ayuda\n"
        "\n"
        "En chat: /salir, /salud, /descubre, /evoluciona, /guarda <archivo>,\n"
        "         /impacto <c>, /prereq <c>, /explica <c>, /causa <c>, /reglas\n";
}

std::string join_args(int argc, char** argv, int from) {
    std::ostringstream out;
    for (int i = from; i < argc; ++i) {
        if (i > from) out << " ";
        out << argv[i];
    }
    return out.str();
}

std::vector<std::string> split_words(const std::string& text) {
    std::istringstream in(text);
    std::vector<std::string> out;
    std::string w;
    while (in >> w) out.push_back(w);
    return out;
}

/// Splits "a b c => d" into {a,b,c} and d. Returns false if there is no "=>".
bool split_arrow(const std::string& text, std::vector<std::string>& left, std::string& right) {
    const auto pos = text.find("=>");
    if (pos == std::string::npos) return false;
    left = split_words(text.substr(0, pos));
    const auto tail = split_words(text.substr(pos + 2));
    if (tail.empty()) return false;
    right = tail.front();
    return !left.empty();
}

nexus::ConceptId resolve(const nexus::AtomStore& store, const std::string& name) {
    if (const nexus::Concept* c = store.find_by_canonical(name)) return c->id();
    const auto byName = store.find_by_name(name);
    if (!byName.empty()) return byName.front();
    return nexus::ConceptId{};
}

std::string name_of(const nexus::AtomStore& store, nexus::ConceptId id) {
    if (const nexus::Concept* c = store.find(id)) return c->name();
    return "#" + std::to_string(id.value());
}

void print_concept_list(const nexus::AtomStore& store, const std::vector<nexus::ConceptId>& ids) {
    if (ids.empty()) {
        std::cout << "  (nada)\n";
        return;
    }
    for (std::size_t i = 0; i < ids.size(); ++i) {
        std::cout << "  " << (i + 1) << ". " << name_of(store, ids[i]) << "\n";
    }
}

}  // namespace

int main(int argc, char** argv) {
    using namespace nexus;

    std::string configPath;
    std::string command = "chat";
    std::string argument;

    int i = 1;
    if (i < argc && std::string(argv[i]) == "--config") {
        if (i + 1 >= argc) {
            std::cerr << "error: --config requiere una ruta\n";
            return 2;
        }
        configPath = argv[i + 1];
        i += 2;
    }
    if (i < argc) {
        command = argv[i];
        ++i;
    }
    // "--load <archivo>" como opcion global (antes del texto del comando) carga
    // el estado persistido en CUALQUIER comando. Se extrae aqui para que el
    // argumento del comando quede limpio.
    std::string globalLoad;
    {
        std::vector<std::string> rest;
        for (int k = i; k < argc; ++k) {
            const std::string a = argv[k];
            if (a == "--load" && k + 1 < argc) {
                globalLoad = argv[k + 1];
                ++k;
                continue;
            }
            rest.push_back(a);
        }
        std::ostringstream os;
        for (std::size_t k = 0; k < rest.size(); ++k) {
            if (k) os << ' ';
            os << rest[k];
        }
        argument = os.str();
    }


    Config config;
    if (!configPath.empty()) {
        try {
            config = Config::from_file(configPath);
        } catch (const std::exception& e) {
            std::cerr << "error de configuración: " << e.what() << "\n";
            return 2;
        }
    } else {
        config = default_config();
    }

    const std::string level = config.get_string("log.level", "info");
    if (level == "debug") Logger::instance().set_level(LogLevel::Debug);
    else if (level == "trace") Logger::instance().set_level(LogLevel::Trace);
    else if (level == "warn") Logger::instance().set_level(LogLevel::Warn);
    else if (level == "error") Logger::instance().set_level(LogLevel::Error);

    if (command == "help" || command == "--help" || command == "-h") {
        print_help();
        return 0;
    }

    Nexus nexus(config);

    if (!globalLoad.empty()) {
        std::ifstream in(globalLoad, std::ios::binary);
        if (!in) {
            std::cerr << "error: no se pudo leer el estado " << globalLoad << "\n";
            return 1;
        }
        std::ostringstream buf;
        buf << in.rdbuf();
        if (!nexus.load(buf.str())) {
            std::cerr << "error: estado corrupto o incompatible en " << globalLoad << "\n";
            return 1;
        }
        std::cerr << "[state] cargado " << globalLoad << " ("
                  << nexus.atoms().concept_count() << " conceptos)\n";
    }

    if (command == "parse") {
        if (argument.empty()) {
            std::cerr << "error: parse requiere texto\n";
            return 2;
        }
        const ParsedSentence p = nexus.semantic().parser().parse(argument);
        std::cout << "root=" << p.root << "\n";
        for (std::size_t k = 0; k < p.nodes.size(); ++k) {
            const auto& n = p.nodes[k];
            std::cout << "  [" << k << "] '" << n.text << "' lemma='" << n.lemma
                      << "' pos=" << static_cast<int>(n.pos) << " head=" << n.head
                      << " deprel='" << n.deprel << "'\n";
        }
        const auto mentions = nexus.semantic().parser().parse(argument);
        (void)mentions;
        return 0;
    }



    if (command == "ask") {
        if (argument.empty()) {
            std::cerr << "error: ask requiere texto\n";
            return 2;
        }
        const Response r = nexus.respond(argument);
        std::cout << r.text << "\n";
        return 0;
    }

    if (command == "learn") {
        if (argument.empty()) {
            std::cerr << "error: learn requiere texto\n";
            return 2;
        }
        const auto r = nexus.learn(argument);
        std::cout << (r.understood ? "aprendido: " : "no entendido: ") << r.note << "\n";
        return r.understood ? 0 : 1;
    }

    if (command == "discover") {
        const std::size_t n = argument.empty() ? 5 : static_cast<std::size_t>(std::stoul(argument));
        const auto hypotheses = nexus.discover(n);
        if (hypotheses.empty()) {
            std::cout << "sin hipótesis nuevas\n";
            return 0;
        }
        for (const auto& h : hypotheses) std::cout << h.to_string() << "\n";
        return 0;
    }

    if (command == "health") {
        const auto report = nexus.health();
        std::cout << report.summary << "\n";
        return 0;
    }

    if (command == "dump") {
        std::cout << "concepts:\n";
        nexus.atoms().for_each_concept([&](const Concept& c) {
            std::cout << "  [" << c.id().value() << "] " << c.name()
                      << " canon=" << c.canonical() << "\n";
        });
        std::cout << "relations:\n";
        nexus.atoms().for_each_relation([&](const Relation& r) {
            const Concept* f = nexus.atoms().find(r.from());
            const Concept* t = nexus.atoms().find(r.to());
            std::cout << "  " << (f ? f->name() : "?") << " -"
                      << nexus::to_string(r.kind()) << "-> " << (t ? t->name() : "?")
                      << " [" << r.label() << "]\n";
        });
        return 0;
    }

    if (command == "parse") {
        const std::string text = join_args(argc, argv, 2);
        const auto frame = nexus.semantic().interpret(text);
        std::cout << frame.to_string() << "\n";
        for (auto id : frame.entities) {
            const Concept* c = nexus.atoms().find(id);
            if (c) std::cout << "  entity: " << c->name() << " [" << c->canonical() << "]\n";
        }
        if (frame.agent) {
            const Concept* c = nexus.atoms().find(*frame.agent);
            if (c) std::cout << "  agent: " << c->name() << "\n";
        }
        if (frame.patient) {
            const Concept* c = nexus.atoms().find(*frame.patient);
            if (c) std::cout << "  patient: " << c->name() << "\n";
        }
        if (frame.predicate) {
            const Concept* c = nexus.atoms().find(*frame.predicate);
            if (c) std::cout << "  predicate: " << c->name() << "\n";
        }
        for (auto rid : frame.relations) {
            const Relation* r = nexus.atoms().find(rid);
            if (!r) continue;
            const Concept* f = nexus.atoms().find(r->from());
            const Concept* t = nexus.atoms().find(r->to());
            std::cout << "  rel: " << (f ? f->name() : "?") << " -"
                      << nexus::to_string(r->kind()) << "-> " << (t ? t->name() : "?")
                      << " [" << r->label() << "]\n";
        }
        return 0;
    }

    if (command == "evolve") {
        nexus.evolve();
        const auto report = nexus.health();
        std::cout << "evolución completada: " << report.summary << "\n";
        return 0;
    }

    if (command == "stats") {
        const auto records = Logger::instance().recent(50);
        for (const auto& r : records) {
            std::cout << "[" << r.subsystem << "] " << r.message << "\n";
        }
        return 0;
    }

    if (command == "save") {
        if (argument.empty()) {
            std::cerr << "error: save requiere ruta\n";
            return 2;
        }
        // Binary mode: the state carries a checksum over exact bytes. Text mode
        // would insert CRLF on Windows and break the round-trip.
        std::ofstream out(argument, std::ios::binary | std::ios::trunc);
        if (!out) {
            std::cerr << "error: no se pudo escribir " << argument << "\n";
            return 1;
        }
        out << nexus.save();
        std::cout << "estado guardado en " << argument << "\n";
        return 0;
    }

    if (command == "load") {
        if (argument.empty()) {
            std::cerr << "error: load requiere ruta\n";
            return 2;
        }
        std::ifstream in(argument, std::ios::binary);
        if (!in) {
            std::cerr << "error: no se pudo leer " << argument << "\n";
            return 1;
        }
        std::stringstream buffer;
        buffer << in.rdbuf();
        if (!nexus.load(buffer.str())) {
            std::cerr << "error: formato inválido\n";
            return 1;
        }
        std::cout << "estado cargado\n";
        return 0;
    }

    // ---- Blocks B, C, D, E, F, H, I exposed on the command line -----------

    if (command == "impact") {
        if (argument.empty()) {
            std::cerr << "error: impact requiere un concepto\n";
            return 2;
        }
        const ConceptId id = resolve(nexus.atoms(), argument);
        if (!id.valid()) {
            std::cerr << "concepto desconocido: " << argument << "\n";
            return 1;
        }
        std::cout << "si cambia " << name_of(nexus.atoms(), id) << ", se ven afectados:\n";
        print_concept_list(nexus.atoms(), nexus.impact_of(id));
        return 0;
    }

    if (command == "prereq") {
        if (argument.empty()) {
            std::cerr << "error: prereq requiere un concepto\n";
            return 2;
        }
        const ConceptId id = resolve(nexus.atoms(), argument);
        if (!id.valid()) {
            std::cerr << "concepto desconocido: " << argument << "\n";
            return 1;
        }
        std::cout << "antes de " << name_of(nexus.atoms(), id) << " hace falta, en orden:\n";
        print_concept_list(nexus.atoms(), nexus.prerequisites_of(id));
        return 0;
    }

    if (command == "explain") {
        if (argument.empty()) {
            std::cerr << "error: explain requiere un concepto\n";
            return 2;
        }
        const ConceptId id = resolve(nexus.atoms(), argument);
        if (!id.valid()) {
            std::cerr << "concepto desconocido: " << argument << "\n";
            return 1;
        }
        std::cout << nexus.system_model().explain(id, nexus.atoms()) << "\n";
        return 0;
    }

    if (command == "whatif") {
        const auto words = split_words(argument);
        if (words.size() < 3) {
            std::cerr << "error: whatif requiere <concepto> <valor> <consulta>\n";
            return 2;
        }
        const ConceptId changed = resolve(nexus.atoms(), words[0]);
        const ConceptId query = resolve(nexus.atoms(), words[2]);
        if (!changed.valid() || !query.valid()) {
            std::cerr << "concepto desconocido\n";
            return 1;
        }
        double value = 0.0;
        try {
            value = std::stod(words[1]);
        } catch (const std::exception&) {
            std::cerr << "valor inválido: " << words[1] << "\n";
            return 2;
        }
        const auto cf = nexus.what_if(changed, value, query);
        std::cout << cf.narrative << "\n";
        std::cout << "  base " << static_cast<int>(cf.baseline * 100) << "% -> "
                  << static_cast<int>(cf.counterfactual * 100) << "% (delta "
                  << cf.delta << ")\n";
        if (!cf.causalChain.empty()) {
            std::cout << "  cadena: ";
            for (std::size_t k = 0; k < cf.causalChain.size(); ++k) {
                if (k) std::cout << " -> ";
                std::cout << name_of(nexus.atoms(), cf.causalChain[k]);
            }
            std::cout << "\n";
        }
        return 0;
    }

    if (command == "rootcause") {
        if (argument.empty()) {
            std::cerr << "error: rootcause requiere un concepto\n";
            return 2;
        }
        const ConceptId id = resolve(nexus.atoms(), argument);
        if (!id.valid()) {
            std::cerr << "concepto desconocido: " << argument << "\n";
            return 1;
        }
        const auto rc = nexus.root_cause(id);
        std::cout << rc.summary << "\n";
        return 0;
    }

    if (command == "audit") {
        const auto names = split_words(argument);
        if (names.size() < 2) {
            std::cerr << "error: audit requiere al menos dos conceptos\n";
            return 2;
        }
        std::vector<ConceptId> ids;
        for (const auto& n : names) {
            const ConceptId id = resolve(nexus.atoms(), n);
            if (!id.valid()) {
                std::cerr << "concepto desconocido: " << n << "\n";
                return 1;
            }
            ids.push_back(id);
        }
        ReasoningChain chain;
        for (std::size_t k = 1; k < ids.size(); ++k) {
            Inference step;
            step.mode = Inference::Mode::Deductive;
            step.rule = "cli_chain";
            step.premises.push_back(ids[k - 1]);
            step.conclusion = ids[k];
            step.confidence = 0.8;
            step.depth = k - 1;
            chain.steps.push_back(std::move(step));
        }
        chain.target = ids.back();
        chain.recompute();
        const ChainAudit result = nexus.audit(chain);
        std::cout << result.summary << "\n";
        for (const auto& link : result.weak_links) {
            std::cout << "  eslabón " << link.index << ": " << link.reason
                      << " (severidad " << link.severity << ")\n";
        }
        return result.valid ? 0 : 1;
    }

    if (command == "teach") {
        std::vector<std::string> left;
        std::string right;
        if (!split_arrow(argument, left, right)) {
            std::cerr << "error: teach requiere <ej1> [ej2...] => <consecuente>\n";
            return 2;
        }
        std::vector<ConceptId> examples;
        for (const auto& n : left) {
            const ConceptId id = resolve(nexus.atoms(), n);
            if (!id.valid()) {
                std::cerr << "concepto desconocido: " << n << "\n";
                return 1;
            }
            examples.push_back(id);
        }
        const ConceptId consequent = resolve(nexus.atoms(), right);
        if (!consequent.valid()) {
            std::cerr << "concepto desconocido: " << right << "\n";
            return 1;
        }
        const Rule rule = nexus.learn_rule(examples, consequent);
        std::cout << "regla aprendida: " << rule.to_string() << "\n";
        std::cout << "  confianza " << static_cast<int>(rule.confidence().value * 100) << "%\n";
        return 0;
    }

    if (command == "rules") {
        const auto ids = nexus.atoms().all_rules();
        if (ids.empty()) {
            std::cout << "sin reglas aprendidas\n";
            return 0;
        }
        for (const auto id : ids) {
            const Rule* r = nexus.atoms().find(id);
            if (!r) continue;
            std::cout << r->to_string() << "\n";
            std::cout << "  ";
            for (const auto a : r->antecedents()) std::cout << name_of(nexus.atoms(), a) << " ";
            std::cout << "=> " << name_of(nexus.atoms(), r->consequent()) << "\n";
        }
        return 0;
    }

    if (command == "combine") {
        const auto words = split_words(argument);
        if (words.size() < 2) {
            std::cerr << "error: combine requiere dos conceptos\n";
            return 2;
        }
        const ConceptId a = resolve(nexus.atoms(), words[0]);
        const ConceptId b = resolve(nexus.atoms(), words[1]);
        if (!a.valid() || !b.valid()) {
            std::cerr << "concepto desconocido\n";
            return 1;
        }
        const ConceptId made = nexus.combine(a, b);
        if (!made.valid()) {
            std::cout << "la combinación no superó el umbral de coherencia\n";
            return 1;
        }
        std::cout << "concepto compuesto creado: " << name_of(nexus.atoms(), made) << "\n";
        return 0;
    }

    if (command == "transfer") {
        const auto words = split_words(argument);
        if (words.size() < 2) {
            std::cerr << "error: transfer requiere dos conceptos\n";
            return 2;
        }
        const ConceptId a = resolve(nexus.atoms(), words[0]);
        const ConceptId b = resolve(nexus.atoms(), words[1]);
        if (!a.valid() || !b.valid()) {
            std::cerr << "concepto desconocido\n";
            return 1;
        }
        const auto created = nexus.transfer_knowledge(a, b);
        if (created.empty()) {
            std::cout << "no hay nada transferible entre "
                      << name_of(nexus.atoms(), a) << " y " << name_of(nexus.atoms(), b) << "\n";
            return 0;
        }
        std::cout << "transferidas " << created.size() << " relaciones como hipótesis\n";
        return 0;
    }

    if (command == "correct") {
        std::vector<std::string> left;
        std::string right;
        if (!split_arrow(argument, left, right)) {
            std::cerr << "error: correct requiere <entrada> => <respuesta correcta>\n";
            return 2;
        }
        std::ostringstream input;
        for (std::size_t k = 0; k < left.size(); ++k) {
            if (k) input << " ";
            input << left[k];
        }
        nexus.correct(input.str(), "", right);
        std::cout << "corrección registrada\n";
        return 0;
    }

    // ---- Semilla de conocimiento inicial ---------------------------------

    if (command == "seed") {
        // "seed [archivo_corpus] [archivo_salida]"
        //   - sin argumentos: corpus interno + nexus_state.bin
        //   - un argumento: si termina en .txt se trata como corpus de entrada
        //     y se guarda en nexus_state.bin; si no, es el archivo de salida.
        //   - dos argumentos: corpus de entrada y archivo de salida.
        // El corpus es texto plano: una frase por linea, '#' inicia comentario.
        std::string corpusPath;
        std::string outPath = "nexus_state.bin";
        {
            std::istringstream iss(argument);
            std::vector<std::string> args;
            std::string tok;
            while (iss >> tok) args.push_back(tok);
            if (args.size() == 1) {
                if (args[0].size() > 4 &&
                    args[0].compare(args[0].size() - 4, 4, ".txt") == 0) {
                    corpusPath = args[0];
                } else {
                    outPath = args[0];
                }
            } else if (args.size() >= 2) {
                corpusPath = args[0];
                outPath = args[1];
            }
        }

        static const char* kFacts[] = {
            // ================================================================
            // CORPUS ARGUMENTADO DE FUNDAMENTOS DE PROGRAMACION
            // Cada hecho no es una etiqueta suelta: afirma que es, para que
            // sirve, de que depende o con que se distingue. NEXUS aprende
            // relaciones IsA / Property / Cause / Requires desde ellos.
            // ================================================================

            // ---- 1. CONCEPTOS FUNDAMENTALES --------------------------------
            "la programacion es una disciplina que transforma problemas en representaciones computacionales",
            "la programacion requiere logica computacional",
            "la programacion produce software",
            "un algoritmo es una secuencia finita de pasos",
            "un algoritmo resuelve un problema",
            "un algoritmo requiere precision",
            "un algoritmo tiene entrada y salida",
            "un algoritmo debe terminar",
            "el codigo fuente es un texto escrito en un lenguaje de programacion",
            "el codigo fuente es la entrada de la compilacion",
            "el codigo fuente lo escribe el programador",
            "un lenguaje de programacion es una notacion formal",
            "un lenguaje de programacion define sintaxis",
            "un lenguaje de programacion define semantica",
            "un lenguaje de programacion permite expresar algoritmos",
            "un programa es una implementacion de un algoritmo",
            "un programa se ejecuta en hardware",
            "un programa procesa datos",
            "el software es un conjunto organizado de programas",
            "el software se ejecuta sobre hardware",
            "el software se construye con ingenieria de software",
            "el hardware es un componente fisico",
            "el hardware ejecuta instrucciones",
            "el hardware proporciona recursos al software",
            "la compilacion traduce codigo fuente a codigo maquina",
            "la compilacion detecta errores de sintaxis",
            "la compilacion produce un ejecutable",
            "la compilacion es previa a la ejecucion",
            "la interpretacion ejecuta codigo fuente directamente",
            "la interpretacion no produce un ejecutable",
            "la interpretacion traduce instruccion por instruccion",
            "la ejecucion es el proceso de correr un programa",
            "la ejecucion consume recursos",
            "la sintaxis define la forma valida del codigo",
            "la sintaxis se valida en el analisis sintactico",
            "la semantica define el significado del codigo",
            "la semantica se valida en el analisis semantico",
            "la logica computacional es un razonamiento formal",
            "la logica computacional fundamenta los algoritmos",
            "un paradigma de programacion es un estilo de programacion",
            "un paradigma de programacion condiciona el diseno",
            "un paradigma de programacion determina la estructura del programa",

            // ---- 2. VARIABLES Y TIPOS DE DATOS -----------------------------
            "una variable almacena un valor en memoria",
            "una variable tiene un nombre y un tipo",
            "una variable ocupa una posicion de memoria",
            "una constante es un valor que no cambia",
            "una constante se define una sola vez",
            "la declaracion introduce una variable en el ambito",
            "la declaracion requiere un tipo",
            "la inicializacion asigna un valor inicial",
            "la inicializacion ocurre en la declaracion",
            "la asignacion cambia el valor de una variable",
            "la asignacion requiere una variable declarada",
            "la reasignacion cambia un valor existente",
            "un integer es un numero entero",
            "un integer ocupa memoria fija",
            "un float es un numero decimal de precision simple",
            "un float ocupa menos memoria que un double",
            "un double es un numero decimal de doble precision",
            "un double ofrece mas precision que un float",
            "un string es una cadena de caracteres",
            "un string es inmutable en algunos lenguajes",
            "un character es un caracter individual",
            "un boolean es un valor verdadero o falso",
            "un boolean es el resultado de una comparacion",
            "un array es una coleccion ordenada de elementos",
            "un array se accede por indice",
            "un array tiene tamano fijo en algunos lenguajes",
            "un object es una estructura con propiedades",
            "un object agrupa datos y comportamiento",
            "null representa la ausencia de valor",
            "null debe comprobarse antes de usarse",
            "undefined representa un valor no definido",
            "el tipado estatico fija el tipo en compilacion",
            "el tipado estatico detecta errores antes de ejecutar",
            "el tipado dinamico fija el tipo en ejecucion",
            "el tipado dinamico permite mas flexibilidad",
            "el tipado fuerte impide conversiones implicitas",
            "el tipado debil permite conversiones implicitas",
            "la inferencia de tipos deduce el tipo sin declararlo",
            "la inferencia de tipos reduce la verbosidad",
            "la conversion de tipos transforma un tipo en otro",
            "la conversion de tipos puede perder informacion",
            "la mutabilidad permite cambiar un valor",
            "la inmutabilidad impide cambiar un valor",
            "la inmutabilidad evita efectos secundarios",

            // ---- 3. OPERADORES ---------------------------------------------
            "los operadores aritmeticos realizan calculos numericos",
            "los operadores logicos combinan valores booleanos",
            "los operadores relacionales comparan valores",
            "los operadores de comparacion devuelven un boolean",
            "los operadores de asignacion asignan valores",
            "los operadores bit a bit operan sobre bits",
            "los operadores de incremento aumentan un valor",
            "los operadores de decremento reducen un valor",
            "el operador ternario elige entre dos valores",
            "los operadores de identidad comparan referencias",
            "los operadores de pertenencia comprueban pertenencia",
            "los operadores tienen precedencia",
            "la precedencia determina el orden de evaluacion",

            // ---- 4. ESTRUCTURAS DE CONTROL ---------------------------------
            "un condicional elige entre alternativas",
            "un condicional evalua una condicion booleana",
            "if ejecuta un bloque si se cumple una condicion",
            "else ejecuta un bloque alternativo",
            "else if encadena condiciones",
            "switch selecciona entre varios casos",
            "switch compara un valor con varios casos",
            "match selecciona entre varios patrones",
            "un bucle repite instrucciones",
            "un bucle requiere una condicion de salida",
            "for repite un numero conocido de veces",
            "while repite mientras se cumpla una condicion",
            "while puede no ejecutarse nunca",
            "do while ejecuta al menos una vez",
            "for each recorre una coleccion",
            "un iterador recorre una coleccion",
            "break interrumpe un bucle",
            "continue salta a la siguiente iteracion",
            "return devuelve un valor de una funcion",
            "return termina la ejecucion de una funcion",
            "yield produce un valor de un generador",
            "el control de flujo dirige la ejecucion",
            "el flujo de ejecucion es el orden de las instrucciones",
            "el flujo de ejecucion puede alterarse con condicionales",

            // ---- 5. FUNCIONES Y PROCEDIMIENTOS -----------------------------
            "una funcion es un bloque de codigo reutilizable",
            "una funcion tiene nombre parametros y retorno",
            "una funcion encapsula logica",
            "un procedimiento es una funcion sin valor de retorno",
            "un parametro es una variable de entrada de una funcion",
            "un argumento es un valor pasado a una funcion",
            "el valor de retorno es el resultado de una funcion",
            "una funcion anonima no tiene nombre",
            "una funcion lambda es una funcion anonima",
            "una funcion recursiva se llama a si misma",
            "la recursion requiere un caso base",
            "una funcion pura no tiene efectos secundarios",
            "una funcion pura depende solo de sus argumentos",
            "una funcion impura tiene efectos secundarios",
            "una funcion de orden superior recibe o devuelve funciones",
            "un closure captura variables de su entorno",
            "un callback es una funcion pasada como argumento",
            "un generador produce valores de forma perezosa",
            "una funcion asincrona devuelve una promesa",
            "la sobrecarga de funciones define varias versiones",
            "el ambito de variables delimita su visibilidad",
            "el scope es el ambito de una variable",
            "el contexto de ejecucion define el entorno de ejecucion",

            // ---- 6. ESTRUCTURAS DE DATOS -----------------------------------
            "un array es una coleccion contigua de elementos",
            "una lista es una coleccion enlazada de elementos",
            "una lista enlazada conecta nodos por referencias",
            "una pila sigue el orden lifo",
            "una cola sigue el orden fifo",
            "un deque permite insertar por ambos extremos",
            "una hash table mapea claves a valores",
            "una hash table ofrece acceso constante promedio",
            "un diccionario asocia claves con valores",
            "un set es una coleccion sin duplicados",
            "una tupla es una coleccion inmutable",
            "un arbol es una estructura jerarquica",
            "un arbol binario tiene dos hijos por nodo",
            "un arbol de busqueda ordena sus nodos",
            "un heap mantiene el minimo o maximo en la raiz",
            "un grafo conecta nodos por aristas",
            "un trie organiza claves por prefijos",
            "la indexacion accede a un elemento por posicion",
            "la insercion añade un elemento",
            "la eliminacion quita un elemento",
            "la busqueda localiza un elemento",
            "el ordenamiento reorganiza elementos",
            "el recorrido visita todos los elementos",
            "la complejidad espacial mide la memoria usada",

            // ---- 7. PROGRAMACION ORIENTADA A OBJETOS -----------------------
            "una clase es una plantilla de objetos",
            "una clase define atributos y metodos",
            "un objeto es una instancia de una clase",
            "un objeto tiene estado y comportamiento",
            "un atributo almacena el estado de un objeto",
            "una propiedad expone un atributo",
            "un metodo define el comportamiento de un objeto",
            "un constructor inicializa un objeto",
            "un destructor libera un objeto",
            "el encapsulamiento oculta el estado interno",
            "la herencia reutiliza una clase base",
            "la herencia crea una jerarquia de clases",
            "el polimorfismo permite tratar objetos distintos igual",
            "la abstraccion oculta los detalles",
            "una interfaz define un contrato",
            "una clase abstracta no se instancia",
            "la composicion contiene objetos",
            "la agregacion referencia objetos",
            "la asociacion relaciona objetos",
            "la sobrecarga define metodos con el mismo nombre",
            "la sobrescritura redefine un metodo heredado",

            // ---- 8. PARADIGMAS ---------------------------------------------
            "la programacion imperativa describe como hacer las cosas",
            "la programacion procedimental organiza en procedimientos",
            "la programacion orientada a objetos organiza en objetos",
            "la programacion funcional compone funciones puras",
            "la programacion funcional evita el estado mutable",
            "la programacion declarativa describe que hacer",
            "la programacion logica se basa en reglas",
            "la programacion reactiva reacciona a flujos de datos",
            "la programacion concurrente ejecuta tareas simultaneas",
            "la programacion paralela ejecuta en varios nucleos",
            "la programacion basada en eventos responde a eventos",
            "la programacion estructurada usa bloques de control",
            "la programacion orientada a aspectos separa preocupaciones transversales",

            // ---- 9. GESTION DE MEMORIA -------------------------------------
            "la memoria ram almacena datos en ejecucion",
            "el stack almacena llamadas y variables locales",
            "el stack crece y decrece automaticamente",
            "el heap almacena memoria dinamica",
            "el heap requiere gestion explicita o recolector",
            "la asignacion estatica reserva memoria en compilacion",
            "la asignacion dinamica reserva memoria en ejecucion",
            "un puntero es una direccion de memoria",
            "un puntero puede ser nulo",
            "una referencia es un alias de una variable",
            "una direccion de memoria identifica una posicion",
            "la gestion manual libera memoria explicitamente",
            "la gestion automatica libera memoria automaticamente",
            "el garbage collection libera memoria no usada",
            "el reference counting cuenta referencias",
            "un memory leak es memoria no liberada",
            "un memory leak agota la memoria disponible",
            "un buffer overflow desborda un buffer",
            "un stack overflow desborda el stack",
            "la memory allocation reserva memoria",
            "la memory deallocation libera memoria",
            "ownership es la propiedad de un recurso",
            "borrowing es el prestamo de una referencia",

            // ---- 10. MANEJO DE ERRORES -------------------------------------
            "un error de sintaxis incumple la gramatica",
            "un error de sintaxis impide compilar",
            "un error semantico tiene significado invalido",
            "un error logico produce un resultado incorrecto",
            "un error de ejecucion ocurre durante la ejecucion",
            "una excepcion es un error en tiempo de ejecucion",
            "try delimita un bloque protegido",
            "catch captura una excepcion",
            "finally ejecuta codigo de limpieza",
            "throw lanza una excepcion",
            "una assertion comprueba una condicion",
            "la validacion de datos comprueba su correccion",
            "el manejo de errores gestiona los fallos",
            "la recuperacion ante fallos restaura el sistema",
            "el logging registra eventos",
            "el logging facilita la depuracion",
            "un stack trace muestra la pila de llamadas",
            "la depuracion localiza y corrige errores",

            // ---- 11. PROGRAMACION MODULAR ----------------------------------
            "un modulo agrupa codigo relacionado",
            "un modulo tiene una interfaz publica",
            "un paquete agrupa modulos",
            "una biblioteca es un conjunto de codigo reutilizable",
            "una libreria es un conjunto de codigo reutilizable",
            "un componente es una unidad reutilizable",
            "una dependencia es un modulo requerido",
            "una dependencia puede generar acoplamiento",
            "una importacion trae codigo de otro modulo",
            "una exportacion expone codigo de un modulo",
            "una interfaz entre modulos define su contrato",
            "el acoplamiento mide la dependencia entre modulos",
            "el bajo acoplamiento facilita el cambio",
            "la cohesion mide la relacion interna de un modulo",
            "la alta cohesion concentra responsabilidad",
            "la reutilizacion aprovecha codigo existente",
            "la separacion de responsabilidades divide tareas",
            "el encapsulamiento modular oculta detalles internos",

            // ---- 12. BASES DE DATOS ----------------------------------------
            "una base de datos almacena datos organizados",
            "una base de datos relacional usa tablas",
            "una base de datos nosql no usa tablas",
            "una base de datos nosql escala horizontalmente",
            "sql es un lenguaje de consulta",
            "una tabla es una coleccion de filas",
            "una fila es un registro de una tabla",
            "una columna es un campo de una tabla",
            "un registro agrupa campos",
            "una clave primaria identifica una fila",
            "una clave foranea referencia otra tabla",
            "un indice acelera las consultas",
            "una consulta recupera datos",
            "una transaccion agrupa operaciones",
            "una transaccion garantiza atomicidad",
            "una relacion conecta tablas",
            "la normalizacion reduce la redundancia",
            "la desnormalizacion mejora el rendimiento",
            "la integridad referencial mantiene coherencia",
            "acid garantiza atomicidad consistencia aislamiento y durabilidad",
            "crud crea lee actualiza y elimina",
            "una migracion cambia el esquema",
            "un cache acelera el acceso a datos",
            "la persistencia de datos conserva la informacion",

            // ---- 13. REDES Y COMUNICACION ----------------------------------
            "un cliente solicita servicios",
            "un servidor proporciona servicios",
            "la arquitectura cliente servidor separa cliente y servidor",
            "http es un protocolo de transferencia",
            "https cifra el trafico http",
            "tcp garantiza entrega ordenada",
            "udp no garantiza entrega",
            "ip direcciona paquetes en la red",
            "dns traduce nombres a direcciones",
            "un socket conecta procesos por red",
            "una api expone funcionalidad",
            "rest es un estilo de api sobre http",
            "graphql permite consultas flexibles",
            "websocket mantiene una conexion bidireccional",
            "json es un formato de datos",
            "xml es un formato de datos etiquetado",
            "la serializacion convierte datos en formato",
            "la deserializacion reconstruye datos",
            "una solicitud pide un recurso",
            "una respuesta devuelve un resultado",
            "la autenticacion verifica identidad",
            "la autorizacion verifica permisos",
            "la latencia mide el retardo",
            "el ancho de banda mide la capacidad",

            // ---- 14. SISTEMAS OPERATIVOS Y PROCESOS ------------------------
            "un sistema operativo gestiona recursos",
            "un proceso es un programa en ejecucion",
            "un hilo es una unidad de ejecucion dentro de un proceso",
            "el multithreading ejecuta varios hilos",
            "el multiprocessing ejecuta varios procesos",
            "la concurrencia intercala tareas",
            "el paralelismo ejecuta tareas a la vez",
            "la planificacion de procesos reparte la cpu",
            "la sincronizacion coordina procesos",
            "un mutex protege una seccion critica",
            "un semaforo controla el acceso a recursos",
            "un deadlock bloquea procesos mutuamente",
            "la comunicacion entre procesos intercambia datos",
            "una variable de entorno configura el entorno",
            "un sistema de archivos organiza datos en disco",
            "los permisos controlan el acceso",
            "el shell interpreta comandos",
            "la terminal ejecuta comandos",
            "un servicio se ejecuta en segundo plano",
            "un daemon es un proceso de fondo",

            // ---- 15. PROGRAMACION ASINCRONA --------------------------------
            "la programacion sincrona espera cada operacion",
            "la programacion asincrona no bloquea",
            "async declara una funcion asincrona",
            "await espera el resultado de una promesa",
            "una promesa representa un valor futuro",
            "un future representa un resultado pendiente",
            "el event loop despacha eventos",
            "la event queue almacena eventos pendientes",
            "un callback se ejecuta al completarse",
            "la programacion basada en eventos responde a eventos",
            "el non blocking io no bloquea el hilo",
            "el task scheduling planifica tareas",
            "una race condition depende del orden de ejecucion",
            "la cancelacion interrumpe una tarea",
            "un timeout limita el tiempo de espera",

            // ---- 16. INGENIERIA DE SOFTWARE --------------------------------
            "el analisis de requisitos define el problema",
            "las especificaciones describen el sistema",
            "la arquitectura de software define la estructura",
            "el diseño de sistemas planifica componentes",
            "el modelado representa el sistema",
            "uml es un lenguaje de modelado",
            "el diseño modular divide en modulos",
            "los patrones de diseño resuelven problemas recurrentes",
            "los principios solid guian el diseño",
            "dry evita la duplicacion",
            "kiss favorece la simplicidad",
            "yagni evita complejidad innecesaria",
            "clean code favorece la legibilidad",
            "la refactorizacion mejora la estructura sin cambiar comportamiento",
            "la escalabilidad permite crecer",
            "la mantenibilidad facilita el mantenimiento",
            "la extensibilidad permite ampliar",
            "la reutilizacion aprovecha codigo existente",
            "la documentacion tecnica describe el sistema",
            "el ciclo de vida del software abarca su desarrollo",

            // ---- 17. ARQUITECTURA DE SOFTWARE ------------------------------
            "la arquitectura monolitica concentra la aplicacion",
            "los microservicios dividen en servicios",
            "los microservicios escalan por servicio",
            "la arquitectura cliente servidor separa cliente y servidor",
            "la arquitectura en capas organiza por niveles",
            "la arquitectura hexagonal aisla el dominio",
            "clean architecture separa responsabilidades",
            "la arquitectura basada en eventos reacciona a eventos",
            "la arquitectura orientada a servicios expone servicios",
            "serverless delega la infraestructura",
            "peer to peer conecta nodos iguales",
            "mvc separa modelo vista y controlador",
            "mvp separa modelo vista y presentador",
            "mvvm separa modelo vista y viewmodel",
            "la arquitectura distribuida reparte en nodos",
            "un servicio proporciona funcionalidad",
            "un contrato define obligaciones",
            "la comunicacion interna conecta componentes",
            "los limites de responsabilidad separan areas",
            "la escalabilidad horizontal añade nodos",
            "la escalabilidad vertical aumenta recursos",
            "la tolerancia a fallos resiste errores",
            "la alta disponibilidad minimiza caidas",
            "la resiliencia recupera del fallo",

            // ---- 18. SEGURIDAD INFORMATICA ---------------------------------
            "la autenticacion verifica identidad",
            "la autorizacion verifica permisos",
            "el cifrado protege la informacion",
            "el hashing produce una huella unica",
            "el hashing no es reversible",
            "la gestion de credenciales protege claves",
            "un token identifica una sesion",
            "jwt es un token firmado",
            "el control de acceso restringe recursos",
            "el principio de minimo privilegio reduce permisos",
            "la validacion de entradas comprueba datos",
            "la sanitizacion limpia datos",
            "sql injection inyecta sql malicioso",
            "xss inyecta scripts maliciosos",
            "csrf falsifica peticiones",
            "la seguridad de apis protege interfaces",
            "la gestion de sesiones controla sesiones",
            "la auditoria registra accesos",
            "la proteccion de datos resguarda informacion",
            "la seguridad de dependencias revisa librerias",
            "el analisis de vulnerabilidades detecta fallos",

            // ---- 19. TESTING Y CONTROL DE CALIDAD --------------------------
            "unit testing prueba unidades aisladas",
            "integration testing prueba integracion entre modulos",
            "system testing prueba el sistema completo",
            "end to end testing prueba el flujo completo",
            "regression testing detecta regresiones",
            "smoke testing detecta fallos basicos",
            "performance testing mide rendimiento",
            "load testing mide carga sostenida",
            "stress testing mide el limite",
            "security testing busca vulnerabilidades",
            "test automation automatiza pruebas",
            "test coverage mide el codigo cubierto",
            "mocking simula dependencias",
            "stubbing proporciona respuestas controladas",
            "las assertions verifican resultados",
            "un test case prueba un escenario",
            "una test suite agrupa pruebas",
            "el debugging localiza errores",
            "el profiling mide el consumo de recursos",
            "el analisis estatico revisa sin ejecutar",
            "el analisis dinamico revisa en ejecucion",

            // ---- 20. CONTROL DE VERSIONES ----------------------------------
            "git es un sistema de control de versiones",
            "un repositorio almacena el historial",
            "un commit registra un cambio",
            "una branch aísla una linea de trabajo",
            "un merge combina ramas",
            "un rebase reescribe el historial",
            "un pull request propone un cambio",
            "un conflicto ocurre al combinar cambios",
            "un tag marca una version",
            "el versionado semantico numera versiones",
            "el historial de cambios registra la evolucion",
            "la gestion de releases publica versiones",
            "la integracion continua integra cambios frecuentes",
            "la entrega continua mantiene el software entregable",
            "el despliegue continuo publica automaticamente",
            "ci cd automatiza integracion y despliegue",

            // ---- 21. DESARROLLO DE APLICACIONES ----------------------------
            "el desarrollo frontend construye la interfaz",
            "el desarrollo backend construye la logica del servidor",
            "el desarrollo full stack cubre frontend y backend",
            "el desarrollo web construye aplicaciones web",
            "el desarrollo movil construye aplicaciones moviles",
            "el desarrollo de escritorio construye aplicaciones nativas",
            "html estructura el contenido web",
            "css define el estilo visual",
            "javascript aporta interactividad",
            "typescript añade tipos a javascript",
            "el dom representa el documento",
            "un componente es una unidad de interfaz",
            "los eventos disparan comportamiento",
            "el responsive design adapta la interfaz",
            "la gestion del estado controla los datos de la interfaz",
            "el renderizado dibuja la interfaz",
            "un servidor atiende peticiones",
            "las rutas dirigen peticiones",
            "un controlador gestiona una peticion",
            "el middleware procesa antes del controlador",
            "la logica de negocio implementa las reglas",
            "la interfaz grafica permite la interaccion",
            "el ciclo de vida de una aplicacion abarca su ejecucion",

            // ---- 22. COMPILADORES E INTERPRETES ----------------------------
            "el analisis lexico produce tokens",
            "el analisis sintactico construye el arbol de sintaxis",
            "el analisis semantico valida el significado",
            "el arbol de sintaxis abstracta representa la estructura",
            "la representacion intermedia facilita la optimizacion",
            "la optimizacion de codigo mejora el rendimiento",
            "la generacion de codigo produce codigo maquina",
            "el bytecode es codigo intermedio",
            "una maquina virtual ejecuta bytecode",
            "la compilacion jit compila en ejecucion",
            "el runtime soporta la ejecucion",
            "el linking enlaza modulos",
            "el loader carga el programa en memoria",

            // ---- 23. ALGORITMOS Y COMPLEJIDAD ------------------------------
            "la busqueda lineal recorre elemento por elemento",
            "la busqueda binaria divide el espacio ordenado",
            "bubble sort ordena comparando vecinos",
            "merge sort divide y combina",
            "quick sort particiona y ordena",
            "heap sort usa un heap",
            "la recursion resuelve un problema con subproblemas",
            "el backtracking prueba y retrocede",
            "divide and conquer divide el problema",
            "la programacion dinamica reutiliza subproblemas",
            "los algoritmos voraces eligen el optimo local",
            "los algoritmos de grafos recorren nodos",
            "bfs recorre por niveles",
            "dfs recorre en profundidad",
            "dijkstra calcula el camino minimo",
            "a estrella busca con heuristica",
            "la complejidad temporal mide el tiempo",
            "la complejidad espacial mide la memoria",
            "la notacion big o describe el crecimiento",
            "big omega describe la cota inferior",
            "big theta describe la cota ajustada",
            "los problemas p se resuelven en tiempo polinomial",
            "los problemas np se verifican en tiempo polinomial",
            "np completo es la clase mas dificil de np",
            "np dificil es al menos tan dificil como np completo",

            // ---- 24. OPTIMIZACION Y RENDIMIENTO ----------------------------
            "la optimizacion algoritmica reduce la complejidad",
            "la optimizacion de memoria reduce el consumo",
            "la optimizacion de cpu reduce el tiempo",
            "el profiling identifica cuellos de botella",
            "el benchmarking mide el rendimiento",
            "el caching reutiliza resultados",
            "el lazy loading carga bajo demanda",
            "la paralelizacion reparte el trabajo",
            "la vectorizacion procesa por lotes",
            "la reduccion de complejidad mejora la escalabilidad",
            "la optimizacion de consultas acelera la base de datos",
            "la gestion de recursos evita el desperdicio",
            "la eliminacion de operaciones redundantes ahorra trabajo",
            "la optimizacion de compilacion mejora el binario",
            "la reduccion de latencia mejora la respuesta",

            // ---- 25. DEVOPS E INFRAESTRUCTURA ------------------------------
            "devops une desarrollo y operaciones",
            "docker empaqueta aplicaciones en contenedores",
            "un contenedor aísla la aplicacion",
            "una maquina virtual emula hardware",
            "kubernetes orquesta contenedores",
            "la orquestacion gestiona contenedores",
            "la automatizacion reduce el trabajo manual",
            "un pipeline automatiza el flujo de entrega",
            "la infraestructura como codigo define recursos en texto",
            "el cloud computing ofrece recursos bajo demanda",
            "el despliegue publica el software",
            "la monitorizacion observa el sistema",
            "la observabilidad permite entender el sistema",
            "los logs registran eventos",
            "las metricas cuantifican el estado",
            "la trazabilidad sigue el recorrido de una operacion",
            "la recuperacion ante desastres restaura el servicio",

            // ---- 26. CONCEPTOS AVANZADOS -----------------------------------
            "la metaprogramacion manipula el propio codigo",
            "reflection inspecciona el codigo en ejecucion",
            "la introspeccion examina el propio estado",
            "generics parametriza tipos",
            "templates parametrizan codigo",
            "macros expanden codigo",
            "un type system define tipos",
            "la inferencia de tipos deduce el tipo sin declararlo",
            "los tipos algebraicos combinan tipos",
            "pattern matching selecciona por patrones",
            "dependency injection inyecta dependencias",
            "inversion of control invierte el control",
            "la programacion orientada a aspectos separa preocupaciones transversales",
            "domain driven design modela el dominio",
            "event sourcing registra eventos",
            "cqrs separa lectura y escritura",
            "reactive programming reacciona a eventos",
            "distributed computing reparte el computo",
            "los sistemas de tiempo real respetan plazos",
            "la programacion de bajo nivel usa recursos directos",
            "la programacion de sistemas construye sistemas",
            "la programacion gpu usa la gpu",
            "la computacion paralela ejecuta en paralelo",
            "la computacion cuantica usa qubits",

            // ---- 27. PRINCIPIOS UNIVERSALES --------------------------------
            "el determinismo produce el mismo resultado",
            "la modularidad divide en modulos",
            "la abstraccion oculta los detalles",
            "el encapsulamiento oculta el estado interno",
            "la reutilizacion aprovecha codigo existente",
            "la separacion de responsabilidades divide tareas",
            "la cohesion mide la relacion interna de un modulo",
            "el bajo acoplamiento reduce dependencias",
            "la consistencia mantiene coherencia",
            "la previsibilidad produce resultados esperados",
            "la robustez resiste errores",
            "la escalabilidad permite crecer",
            "la mantenibilidad facilita el mantenimiento",
            "la testabilidad facilita las pruebas",
            "la portabilidad permite ejecutar en varios entornos",
            "la eficiencia optimiza recursos",
            "la integridad mantiene los datos correctos",
            "la tolerancia a fallos resiste errores",
            "la simplicidad reduce complejidad",
            "la legibilidad facilita la lectura",
            "la extensibilidad permite ampliar",

            // ---- 28. FAMILIAS DE LENGUAJES ---------------------------------
            "assembly es un lenguaje de bajo nivel",
            "machine code es un lenguaje de bajo nivel",
            "c es un lenguaje de sistemas",
            "c++ es un lenguaje de sistemas",
            "rust es un lenguaje de sistemas",
            "python es un lenguaje generalista",
            "java es un lenguaje generalista",
            "c sharp es un lenguaje generalista",
            "javascript es un lenguaje web",
            "typescript es un lenguaje web",
            "php es un lenguaje web",
            "haskell es un lenguaje funcional",
            "elixir es un lenguaje funcional",
            "f sharp es un lenguaje funcional",
            "julia es un lenguaje cientifico",
            "r es un lenguaje cientifico",
            "matlab es un lenguaje cientifico",
            "sql es un lenguaje de bases de datos",
            "prolog es un lenguaje logico",
            "verilog es un lenguaje de hardware",
            "vhdl es un lenguaje de hardware",
            "bash es un lenguaje de scripting",
            "powershell es un lenguaje de scripting",
            "lua es un lenguaje de scripting",

            // ---- 29. MODELO GENERAL DE FUNCIONAMIENTO ----------------------
            "la entrada recibe datos",
            "la validacion comprueba los datos",
            "el procesamiento ejecuta operaciones",
            "la gestion de estado administra datos",
            "la interaccion comunica con otros sistemas",
            "la salida genera resultados",
            "la evaluacion comprueba resultados",
            "la retroalimentacion reutiliza resultados",
            "la entrada precede a la validacion",
            "la validacion precede al procesamiento",
            "el procesamiento precede a la salida",

            // ---- 30. PRINCIPIO FUNDAMENTAL ---------------------------------
            "la programacion transforma problemas en representaciones computacionales",
            "un sistema de software recibe procesa y produce informacion",
            "un sistema de software gestiona condiciones normales y excepcionales",
        };

        std::size_t learned = 0;
        std::size_t failed = 0;

        auto teach = [&](const std::string& fact) {
            const auto r = nexus.learn(fact);
            if (r.understood) {
                ++learned;
            } else {
                ++failed;
                std::cout << "  no entendido: " << fact << " (" << r.note << ")\n";
            }
        };

        if (!corpusPath.empty()) {
            std::ifstream in(corpusPath);
            if (!in) {
                std::cerr << "error: no se pudo leer el corpus " << corpusPath << "\n";
                return 1;
            }
            std::string line;
            while (std::getline(in, line)) {
                // Quita CR de Windows y espacios de los extremos.
                while (!line.empty() &&
                       (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
                    line.pop_back();
                }
                std::size_t start = 0;
                while (start < line.size() && (line[start] == ' ' || line[start] == '\t')) {
                    ++start;
                }
                line.erase(0, start);
                if (line.empty() || line[0] == '#') continue;
                teach(line);
            }
            std::cout << "corpus leido de " << corpusPath << "\n";
        } else {
            for (const char* fact : kFacts) {
                teach(fact);
            }
        }

        std::ofstream out(outPath, std::ios::binary | std::ios::trunc);
        if (!out) {
            std::cerr << "error: no se pudo escribir " << outPath << "\n";
            return 1;
        }
        const std::string data = nexus.save();
        out.write(data.data(), static_cast<std::streamsize>(data.size()));


        std::cout << "semilla aplicada\n";
        std::cout << "  hechos aprendidos: " << learned << "\n";
        std::cout << "  hechos rechazados: " << failed << "\n";
        std::cout << "  conceptos: " << nexus.atoms().concept_count() << "\n";
        std::cout << "  estado guardado en " << outPath << " (" << data.size() << " bytes)\n";
        return 0;
    }

    // ---- Domain knowledge: code generation (blocks J, K, L, M, N) --------


    if (command == "ingest") {
        // La ruta puede contener espacios: el proyecto es la primera palabra y
        // todo lo demas es la ruta.
        const auto space = argument.find(' ');
        if (space == std::string::npos) {
            std::cerr << "error: ingest requiere <proyecto> <ruta>\n";
            return 2;
        }
        const std::string project = argument.substr(0, space);
        std::string root = argument.substr(space + 1);
        while (!root.empty() && root.front() == ' ') root.erase(root.begin());
        // Sufijos opcionales: " --load <archivo>" carga el corpus previo y
        // " --save <archivo>" lo persiste al terminar. Permiten acumular entre
        // invocaciones del CLI, que son procesos distintos.
        std::string savePath;
        std::string loadPath;
        auto take_flag = [&root](const std::string& flag, std::string& out) {
            const auto pos = root.rfind(flag);
            if (pos == std::string::npos) return;
            out = root.substr(pos + flag.size());
            root = root.substr(0, pos);
        };
        take_flag(" --save ", savePath);
        take_flag(" --load ", loadPath);
        if (!loadPath.empty()) {
            std::ifstream prior(loadPath);
            if (!prior) {
                std::cerr << "no se pudo leer " << loadPath << "\n";
                return 1;
            }
            std::stringstream buffer;
            buffer << prior.rdbuf();
            if (!nexus.load(buffer.str())) {
                std::cerr << "estado inválido en " << loadPath << "\n";
                return 1;
            }
        }
        const auto report = nexus.ingest_project(project, root);
        std::cout << "proyecto " << report.project << "\n";
        std::cout << "  archivos: " << report.files_scanned << " (saltados "
                  << report.files_skipped << ")\n";
        std::cout << "  patrones: " << report.patterns_found << "\n";
        std::cout << "  errores:  " << report.errors_found << "\n";
        for (const auto& s : report.skipped_reasons) std::cout << "  aviso: " << s << "\n";
        for (const auto& f : report.failed_patterns)
            std::cout << "  no verificado: " << f << "\n";
        if (!savePath.empty()) {
            std::ofstream out(savePath);
            if (!out) {
                std::cerr << "no se pudo escribir " << savePath << "\n";
                return 1;
            }
            out << nexus.save();
            std::cout << "  corpus guardado en " << savePath << "\n";
        }
        return 0;
    }

    if (command == "patterns") {
        if (!argument.empty() && argument.rfind("--load ", 0) == 0) {
            std::ifstream in(argument.substr(7));
            std::stringstream buffer;
            buffer << in.rdbuf();
            nexus.load(buffer.str());
            argument.clear();
        }
        const auto& ps = nexus.domain().patterns();
        if (ps.empty()) {
            std::cout << "corpus vacío: usa 'ingest <proyecto> <ruta>' primero\n";
            return 0;
        }
        std::size_t shown = 0;
        for (const auto& p : ps) {
            if (!argument.empty() && p.language != argument) continue;
            std::cout << domain::format_pattern(p) << "\n";
            if (++shown >= 60) {
                std::cout << "  ... (" << ps.size() << " en total)\n";
                break;
            }
        }
        return 0;
    }

    if (command == "generate") {
        auto words = split_words(argument);
        // "--load <archivo>" opcional al principio: carga el corpus antes de generar.
        if (words.size() >= 3 && words[0] == "--load") {
            std::ifstream in(words[1]);
            if (!in) {
                std::cerr << "no se pudo leer " << words[1] << "\n";
                return 1;
            }
            std::stringstream buffer;
            buffer << in.rdbuf();
            if (!nexus.load(buffer.str())) {
                std::cerr << "estado inválido en " << words[1] << "\n";
                return 1;
            }
            words.erase(words.begin(), words.begin() + 2);
        }
        if (words.empty()) {
            std::cerr << "error: generate requiere <lenguaje> <intención...>\n";
            return 2;
        }
        const std::string language = words[0];
        std::ostringstream intent;
        for (std::size_t k = 1; k < words.size(); ++k) {
            if (k > 1) intent << " ";
            intent << words[k];
        }
        const auto result = nexus.generate_code(intent.str(), domain::Competence::Abstract,
                                                language, {});
        if (!result.ok) {
            std::cout << "no se pudo generar: " << result.reason << "\n";
            return 1;
        }
        std::cout << domain::CodeSynthesizer::explain(result.best) << "\n";
        std::cout << "\n" << result.best.code << "\n";
        if (!result.alternatives.empty()) {
            std::cout << "\nalternativas: " << result.alternatives.size() << "\n";
        }
        return 0;
    }

    if (command == "diagnose") {
        std::string text = argument;
        if (text.empty()) {
            std::stringstream buffer;
            buffer << std::cin.rdbuf();
            text = buffer.str();
        }
        const auto found = nexus.diagnose(text);
        if (found.empty()) {
            std::cout << "sin patrones de error reconocidos\n";
            return 0;
        }
        for (const auto& e : found) std::cout << domain::format_error(e) << "\n";
        return 0;
    }

    if (command == "learn-path") {
        if (argument.empty()) {
            std::cerr << "error: learn-path requiere un concepto\n";
            return 2;
        }
        const auto path = nexus.learning_path(argument);
        if (path.empty()) {
            std::cout << "sin prerequisitos (o concepto desconocido)\n";
            return 0;
        }
        std::cout << "para entender " << argument << ", en orden:\n";
        for (std::size_t k = 0; k < path.size(); ++k) {
            std::cout << "  " << (k + 1) << ". " << path[k] << "\n";
        }
        return 0;
    }

    if (command == "learn-gaps") {
        if (argument.empty()) {
            std::cerr << "error: learn-gaps requiere un concepto\n";
            return 2;
        }
        const auto gaps = nexus.learning_gaps(argument);
        if (gaps.empty()) {
            std::cout << "nada falta para " << argument << "\n";
            return 0;
        }
        std::cout << "falta antes de " << argument << ":\n";
        for (const auto& g : gaps) std::cout << "  - " << g << "\n";
        return 0;
    }

    if (command == "domain") {
        if (!argument.empty() && argument.rfind("--load ", 0) == 0) {
            std::ifstream in(argument.substr(7));
            std::stringstream buffer;
            buffer << in.rdbuf();
            nexus.load(buffer.str());
        }
        std::cout << nexus.domain_summary();
        return 0;
    }

    // --- Sustrato neuronal: vecinos por similitud hipervectorial -----------
    if (command == "neural" || command == "neural-similar") {
        const ConceptId id = resolve(nexus.atoms(), argument);
        if (!id.valid()) {
            std::cerr << "concepto desconocido: " << argument << "\n";
            return 2;
        }
        const auto near = nexus.neural_neighbours(id, 8);
        if (near.empty()) {
            std::cout << "(sin vectores para ese concepto; enseñe algo primero)\n";
            return 0;
        }
        const auto name_of = [&](ConceptId cid) {
            const Concept* c = nexus.atoms().find(cid);
            return c ? c->name() : std::string("?");
        };
        std::cout << "Vecinos de " << name_of(id) << " (similitud):\n";
        for (const auto& n : near) {
            std::cout << "  " << name_of(n.id) << "  " << n.similarity << "\n";
        }
        return 0;
    }

    // --- Persistencia SQLite -------------------------------------------------
    if (command == "sqlite-save") {
        const std::string path =
            argument.empty() ? config.get_string("storage.sqlite_path", "data/nexus.db")
                             : argument;
        std::string error;
        if (!nexus.save_sqlite(path, &error)) {
            std::cerr << "error SQLite: " << error << "\n";
            return 1;
        }
        std::cout << "estado guardado en SQLite: " << path << "\n";
        return 0;
    }
    if (command == "sqlite-load") {
        const std::string path =
            argument.empty() ? config.get_string("storage.sqlite_path", "data/nexus.db")
                             : argument;
        std::string error;
        if (!nexus.load_sqlite(path, &error)) {
            std::cerr << "error SQLite: " << error << "\n";
            return 1;
        }
        std::cout << "estado cargado desde SQLite: " << path << " ("
                  << nexus.atoms().concept_count() << " conceptos)\n";
        return 0;
    }
    if (command == "sqlite-info") {
        const std::string path =
            argument.empty() ? config.get_string("storage.sqlite_path", "data/nexus.db")
                             : argument;
        storage::SqliteStore store;
        if (!store.open(path)) {
            std::cerr << "no se pudo abrir " << path << ": " << store.error() << "\n";
            return 1;
        }
        std::cout << "esquema v" << store.schema_version() << "\n";
        std::cout << "  conceptos: " << store.row_count("concepts") << "\n";
        std::cout << "  relaciones: " << store.row_count("relations") << "\n";
        std::cout << "  reglas: " << store.row_count("rules") << "\n";
        std::cout << "  eventos: " << store.row_count("events") << "\n";
        std::cout << "  documentos web: " << store.row_count("web_documents") << "\n";
        return 0;
    }

    // --- Adquisición web -----------------------------------------------------
    if (command == "web-learn" || command == "web-loop") {
        std::vector<std::string> urls;
        {
            std::istringstream ss(argument);
            std::string item;
            while (std::getline(ss, item, ',')) {
                if (!item.empty()) urls.push_back(item);
            }
        }
        if (urls.empty()) {
            const std::string configured = config.get_string("web.sources", "");
            std::istringstream ss(configured);
            std::string item;
            while (std::getline(ss, item, ',')) {
                if (!item.empty()) urls.push_back(item);
            }
        }
        if (urls.empty()) {
            std::cerr << "sin URLs: pase 'web-learn <url1,url2>' o configure web.sources\n";
            return 2;
        }

        storage::SqliteStore store;
        const std::string sqlitePath = config.get_string("storage.sqlite_path", "data/nexus.db");
        if (store.open(sqlitePath)) store.ensure_schema();

        acquisition::WebCycle cycle(nexus, store.is_open() ? &store : nullptr);
        const std::size_t maxSentences = static_cast<std::size_t>(
            config.get_int("web.max_sentences_per_document", 40));

        if (command == "web-learn") {
            const auto report = cycle.run(urls, maxSentences);
            std::cout << report.summary() << "\n";
            for (const auto& e : report.errors) std::cout << "  error: " << e << "\n";
            for (const auto& f : report.facts) {
                std::cout << "  [" << (f.learned ? "ok" : "no") << "] " << f.sentence << "\n";
            }
            return 0;
        }

        const int minutes = config.get_int("web.interval_minutes", 60);
        std::atomic<bool> stop{false};
        std::cout << "adquisición periódica cada " << minutes << " min; Ctrl+C para salir\n";
        cycle.run_periodic(urls, minutes, &stop, maxSentences);
        return 0;
    }

    // --- Modelo de lenguaje neuronal (gramática aprendida) -------------------
    if (command == "lm-train") {
        std::string source = argument;
        int epochs = 3;
        std::string savePath;

        auto take_flag = [&](const std::string& flag, std::string& out) {
            const std::size_t pos = source.find(flag);
            if (pos == std::string::npos) return false;
            const std::size_t start = pos + flag.size();
            const std::size_t end = source.find(' ', start);
            out = source.substr(start, end == std::string::npos ? std::string::npos : end - start);
            source.erase(pos, (end == std::string::npos ? source.size() : end) - pos);
            return true;
        };
        std::string epochsText;
        if (take_flag(" --epochs ", epochsText)) epochs = std::max(1, std::atoi(epochsText.c_str()));
        take_flag(" --save ", savePath);

        while (!source.empty() && std::isspace(static_cast<unsigned char>(source.front())))
            source.erase(source.begin());
        while (!source.empty() && std::isspace(static_cast<unsigned char>(source.back())))
            source.pop_back();

        std::string text;
        if (!source.empty() && std::filesystem::exists(source)) {
            std::ifstream f(source, std::ios::binary);
            if (!f) {
                std::cerr << "lm-train: no se pudo leer " << source << "\n";
                return 1;
            }
            text.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        } else {
            text = source;
        }
        if (text.empty()) {
            std::cerr << "lm-train: pase un archivo o un texto\n";
            return 2;
        }

        const lm::TrainReport report = nexus.lm_train(text, epochs);
        if (report.steps == 0) {
            std::cerr << "lm-train: el corpus es demasiado corto para entrenar\n";
            return 1;
        }
        std::cout << "tokens " << report.tokens << ", pasos " << report.steps << "\n";
        std::cout << "perdida " << report.initialLoss << " -> " << report.finalLoss
                  << " (perplejidad " << report.perplexity << ")\n";
        std::cout << "vocabulario " << nexus.lm_vocab_size() << ", parametros "
                  << nexus.lm_parameter_count() << "\n";
        if (!savePath.empty()) {
            std::string err;
            if (nexus.lm_save(savePath, &err)) {
                std::cout << "modelo guardado en " << savePath << "\n";
            } else {
                std::cerr << "no se pudo guardar: " << err << "\n";
                return 1;
            }
        }
        return 0;
    }

    if (command == "lm-generate") {
        std::string prompt = argument;
        std::string loadPath;
        lm::SampleOptions options;

        auto take_flag = [&](const std::string& flag, std::string& out) {
            const std::size_t pos = prompt.find(flag);
            if (pos == std::string::npos) return false;
            const std::size_t start = pos + flag.size();
            const std::size_t end = prompt.find(' ', start);
            out = prompt.substr(start, end == std::string::npos ? std::string::npos : end - start);
            prompt.erase(pos, (end == std::string::npos ? prompt.size() : end) - pos);
            return true;
        };
        std::string flagValue;
        if (take_flag(" --load ", flagValue)) loadPath = flagValue;
        if (take_flag(" --max ", flagValue)) options.maxTokens = static_cast<std::size_t>(std::atoi(flagValue.c_str()));
        if (take_flag(" --temp ", flagValue)) options.temperature = std::atof(flagValue.c_str());
        if (take_flag(" --topk ", flagValue)) options.topK = static_cast<std::size_t>(std::atoi(flagValue.c_str()));
        if (take_flag(" --topp ", flagValue)) options.topP = std::atof(flagValue.c_str());
        if (take_flag(" --seed ", flagValue)) options.seed = std::strtoull(flagValue.c_str(), nullptr, 10);

        while (!prompt.empty() && std::isspace(static_cast<unsigned char>(prompt.front())))
            prompt.erase(prompt.begin());
        while (!prompt.empty() && std::isspace(static_cast<unsigned char>(prompt.back())))
            prompt.pop_back();

        if (!loadPath.empty()) {
            std::string err;
            if (!nexus.lm_load(loadPath, &err)) {
                std::cerr << "lm-generate: " << err << "\n";
                return 1;
            }
        }
        if (!nexus.lm_ready()) {
            std::cerr << "lm-generate: el modelo no esta entrenado (use lm-train antes)\n";
            return 2;
        }
        std::cout << nexus.lm_generate(prompt, options) << "\n";
        return 0;
    }

    if (command == "lm-info") {
        std::cout << "modelo de lenguaje: " << (nexus.lm_ready() ? "entrenado" : "sin entrenar") << "\n";
        if (nexus.lm_ready()) {
            std::cout << "  vocabulario: " << nexus.lm_vocab_size() << "\n";
            std::cout << "  parametros: " << nexus.lm_parameter_count() << "\n";
            std::cout << "  tokens vistos: " << nexus.lm_tokens_seen() << "\n";
        }
        return 0;
    }

    if (command != "chat") {
        std::cerr << "comando desconocido: " << command << "\n";
        print_help();
        return 2;
    }

    // Interactive chat.
    std::cout << "NEXUS Alpha — escribe /salir para terminar\n";
    std::string line;
    while (true) {
        std::cout << "\n> " << std::flush;
        if (!std::getline(std::cin, line)) break;
        if (line.empty()) continue;

        if (line == "/salir" || line == "/exit" || line == "/quit") break;
        if (line == "/salud" || line == "/health") {
            std::cout << nexus.health().summary << "\n";
            continue;
        }
        if (line == "/descubre" || line == "/discover") {
            const auto hypotheses = nexus.discover(5);
            if (hypotheses.empty()) {
                std::cout << "sin hipótesis nuevas\n";
            } else {
                for (const auto& h : hypotheses) std::cout << "  " << h.to_string() << "\n";
            }
            continue;
        }
        if (line == "/evoluciona" || line == "/evolve") {
            nexus.evolve();
            std::cout << "evolución completada\n";
            continue;
        }
        if (line == "/reglas" || line == "/rules") {
            const auto ids = nexus.atoms().all_rules();
            if (ids.empty()) {
                std::cout << "sin reglas aprendidas\n";
            } else {
                for (const auto id : ids) {
                    if (const Rule* r = nexus.atoms().find(id)) {
                        std::cout << "  " << r->to_string() << "\n";
                    }
                }
            }
            continue;
        }
        if (line.rfind("/impacto ", 0) == 0) {
            const ConceptId id = resolve(nexus.atoms(), line.substr(9));
            if (!id.valid()) std::cout << "concepto desconocido\n";
            else print_concept_list(nexus.atoms(), nexus.impact_of(id));
            continue;
        }
        if (line.rfind("/prereq ", 0) == 0) {
            const ConceptId id = resolve(nexus.atoms(), line.substr(8));
            if (!id.valid()) std::cout << "concepto desconocido\n";
            else print_concept_list(nexus.atoms(), nexus.prerequisites_of(id));
            continue;
        }
        if (line.rfind("/explica ", 0) == 0) {
            const ConceptId id = resolve(nexus.atoms(), line.substr(9));
            if (!id.valid()) std::cout << "concepto desconocido\n";
            else std::cout << nexus.system_model().explain(id, nexus.atoms()) << "\n";
            continue;
        }
        if (line.rfind("/causa ", 0) == 0) {
            const ConceptId id = resolve(nexus.atoms(), line.substr(7));
            if (!id.valid()) std::cout << "concepto desconocido\n";
            else std::cout << nexus.root_cause(id).summary << "\n";
            continue;
        }
        if (line.rfind("/guarda ", 0) == 0) {
            const std::string path = line.substr(8);
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            if (!out) {
                std::cout << "no se pudo escribir " << path << "\n";
            } else {
                out << nexus.save();
                std::cout << "estado guardado\n";
            }
            continue;
        }
        if (line == "/ayuda" || line == "/help") {
            std::cout << "/salir /salud /descubre /evoluciona /guarda <ruta>\n"
                         "/impacto <c> /prereq <c> /explica <c> /causa <c> /reglas /ayuda\n";
            continue;
        }

        const Response r = nexus.respond(line);
        std::cout << r.text << "\n";
    }

    std::cout << "\nfin de la sesión\n";
    return 0;
}
