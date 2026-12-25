// Añade --load a ingest: carga el corpus previo antes de ingerir, para que
// varias invocaciones acumulen en el mismo archivo.
const fs = require('fs');
const path = 'interfaces/cli_main.cpp';
let text = fs.readFileSync(path, 'utf8');

const oldBlock = `        // Sufijo opcional: " --save <archivo>" para persistir el corpus.
        std::string savePath;
        const auto savePos = root.rfind(" --save ");
        if (savePos != std::string::npos) {
            savePath = root.substr(savePos + 8);
            root = root.substr(0, savePos);
        }
        const auto report = nexus.ingest_project(project, root);`;

const newBlock = `        // Sufijos opcionales: " --load <archivo>" carga el corpus previo y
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
                std::cerr << "no se pudo leer " << loadPath << "\\n";
                return 1;
            }
            std::stringstream buffer;
            buffer << prior.rdbuf();
            if (!nexus.load(buffer.str())) {
                std::cerr << "estado inválido en " << loadPath << "\\n";
                return 1;
            }
        }
        const auto report = nexus.ingest_project(project, root);`;

if (!text.includes(oldBlock)) {
  console.error('ingest block no encontrado');
  process.exit(1);
}
text = text.replace(oldBlock, newBlock);

fs.writeFileSync(path, text);
console.log('OK. lineas:', text.split('\n').length);
