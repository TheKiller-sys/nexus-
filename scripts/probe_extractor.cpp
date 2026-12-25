#include "domain_knowledge/code_pattern.hpp"

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "uso: probe_extractor <archivo>\n";
        return 2;
    }
    std::ifstream in(argv[1]);
    if (!in) {
        std::cerr << "no se pudo leer " << argv[1] << "\n";
        return 1;
    }
    std::stringstream buffer;
    buffer << in.rdbuf();
    const std::string src = buffer.str();

    nexus::domain::PatternExtractor pe;
    const auto found = pe.from_source("tsx", src, argv[1]);
    std::cout << "patrones extraidos: " << found.size() << "\n";
    for (const auto& p : found) {
        std::cout << "  " << p.id << " [" << p.language << "/" << p.construct << "]\n";
    }
    return 0;
}
