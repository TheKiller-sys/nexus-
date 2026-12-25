// Añade persistencia al CLI: 'ingest' puede guardar el estado con --save,
// y 'generate' puede cargarlo con --load. Sin flags, comportamiento actual.
const fs = require('fs');
const path = 'interfaces/cli_main.cpp';
let text = fs.readFileSync(path, 'utf8');

// 1) ingest: si el argumento contiene " --save <archivo>", guardar al final.
const oldIngest = `        const auto report = nexus.ingest_project(project, root);`;
const newIngest = `        // Sufijo opcional: " --save <archivo>" para persistir el corpus.
        std::string savePath;
        const auto savePos = root.rfind(" --save ");
        if (savePos != std::string::npos) {
            savePath = root.substr(savePos + 8);
            root = root.substr(0, savePos);
        }
        const auto report = nexus.ingest_project(project, root);`;

if (!text.includes(oldIngest)) {
  console.error('ingest anchor no encontrado');
  process.exit(1);
}
text = text.replace(oldIngest, newIngest);

// Añadir el guardado tras imprimir el informe.
const oldReturn = `        for (const auto& f : report.failed_patterns)
            std::cout << "  no verificado: " << f << "\\n";
        return 0;
    }`;
const newReturn = `        for (const auto& f : report.failed_patterns)
            std::cout << "  no verificado: " << f << "\\n";
        if (!savePath.empty()) {
            std::ofstream out(savePath);
            if (!out) {
                std::cerr << "no se pudo escribir " << savePath << "\\n";
                return 1;
            }
            out << nexus.save();
            std::cout << "  corpus guardado en " << savePath << "\\n";
        }
        return 0;
    }`;

if (!text.includes(oldReturn)) {
  console.error('ingest return anchor no encontrado');
  process.exit(1);
}
text = text.replace(oldReturn, newReturn);

// 2) generate: aceptar "--load <archivo>" como primer argumento.
const oldGen = `        const auto words = split_words(argument);
        if (words.empty()) {
            std::cerr << "error: generate requiere <lenguaje> <intención...>\\n";
            return 2;
        }
        const std::string language = words[0];`;

const newGen = `        auto words = split_words(argument);
        // "--load <archivo>" opcional al principio: carga el corpus antes de generar.
        if (words.size() >= 3 && words[0] == "--load") {
            std::ifstream in(words[1]);
            if (!in) {
                std::cerr << "no se pudo leer " << words[1] << "\\n";
                return 1;
            }
            std::stringstream buffer;
            buffer << in.rdbuf();
            if (!nexus.load(buffer.str())) {
                std::cerr << "estado inválido en " << words[1] << "\\n";
                return 1;
            }
            words.erase(words.begin(), words.begin() + 2);
        }
        if (words.empty()) {
            std::cerr << "error: generate requiere <lenguaje> <intención...>\\n";
            return 2;
        }
        const std::string language = words[0];`;

if (!text.includes(oldGen)) {
  console.error('generate anchor no encontrado');
  process.exit(1);
}
text = text.replace(oldGen, newGen);

// 3) patterns y domain: aceptar "--load <archivo>".
const oldPatterns = `    if (command == "patterns") {
        const auto& ps = nexus.domain().patterns();`;
const newPatterns = `    if (command == "patterns") {
        if (!argument.empty() && argument.rfind("--load ", 0) == 0) {
            std::ifstream in(argument.substr(7));
            std::stringstream buffer;
            buffer << in.rdbuf();
            nexus.load(buffer.str());
            argument.clear();
        }
        const auto& ps = nexus.domain().patterns();`;

if (!text.includes(oldPatterns)) {
  console.error('patterns anchor no encontrado');
  process.exit(1);
}
text = text.replace(oldPatterns, newPatterns);

const oldDomain = `    if (command == "domain") {
        std::cout << nexus.domain_summary();`;
const newDomain = `    if (command == "domain") {
        if (!argument.empty() && argument.rfind("--load ", 0) == 0) {
            std::ifstream in(argument.substr(7));
            std::stringstream buffer;
            buffer << in.rdbuf();
            nexus.load(buffer.str());
        }
        std::cout << nexus.domain_summary();`;

if (!text.includes(oldDomain)) {
  console.error('domain anchor no encontrado');
  process.exit(1);
}
text = text.replace(oldDomain, newDomain);

fs.writeFileSync(path, text);
console.log('OK. lineas:', text.split('\n').length);
