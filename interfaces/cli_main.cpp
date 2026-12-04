#include "core/nexus.hpp"
#include "infrastructure/config.hpp"
#include "infrastructure/log.hpp"

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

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
        "  help                 esta ayuda\n"
        "\n"
        "En chat: /salir, /salud, /descubre, /evoluciona, /guarda <archivo>\n";
}

std::string join_args(int argc, char** argv, int from) {
    std::ostringstream out;
    for (int i = from; i < argc; ++i) {
        if (i > from) out << " ";
        out << argv[i];
    }
    return out.str();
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
    argument = join_args(argc, argv, i);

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
        std::ofstream out(argument);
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
        std::ifstream in(argument);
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
        if (line.rfind("/guarda ", 0) == 0) {
            const std::string path = line.substr(8);
            std::ofstream out(path);
            if (!out) {
                std::cout << "no se pudo escribir " << path << "\n";
            } else {
                out << nexus.save();
                std::cout << "estado guardado\n";
            }
            continue;
        }
        if (line == "/ayuda" || line == "/help") {
            std::cout << "/salir /salud /descubre /evoluciona /guarda <ruta> /ayuda\n";
            continue;
        }

        const Response r = nexus.respond(line);
        std::cout << r.text << "\n";
    }

    std::cout << "\nfin de la sesión\n";
    return 0;
}
