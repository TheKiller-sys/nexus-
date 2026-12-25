// Inserta los comandos de dominio en el CLI. Se ejecuta una vez y se borra.
const fs = require('fs');

const path = 'interfaces/cli_main.cpp';
let text = fs.readFileSync(path, 'utf8');
const lines = text.split('\n');

const anchor = '    if (command != "chat") {';
const idx = lines.findIndex((l) => l.trim() === anchor.trim());
if (idx < 0) {
  console.error('anchor no encontrado');
  process.exit(1);
}

const block = [
  '    // ---- Domain knowledge: code generation (blocks J, K, L, M, N) --------',
  '',
  '    if (command == "ingest") {',
  '        const auto words = split_words(argument);',
  '        if (words.size() < 2) {',
  '            std::cerr << "error: ingest requiere <proyecto> <ruta>\\n";',
  '            return 2;',
  '        }',
  '        const auto report = nexus.ingest_project(words[0], words[1]);',
  '        std::cout << "proyecto " << report.project << "\\n";',
  '        std::cout << "  archivos: " << report.files_scanned << " (saltados "',
  '                  << report.files_skipped << ")\\n";',
  '        std::cout << "  patrones: " << report.patterns_found << "\\n";',
  '        std::cout << "  errores:  " << report.errors_found << "\\n";',
  '        for (const auto& s : report.skipped_reasons) std::cout << "  aviso: " << s << "\\n";',
  '        for (const auto& f : report.failed_patterns)',
  '            std::cout << "  no verificado: " << f << "\\n";',
  '        return 0;',
  '    }',
  '',
  '    if (command == "patterns") {',
  '        const auto& ps = nexus.domain().patterns();',
  '        if (ps.empty()) {',
  '            std::cout << "corpus vacío: usa \'ingest <proyecto> <ruta>\' primero\\n";',
  '            return 0;',
  '        }',
  '        std::size_t shown = 0;',
  '        for (const auto& p : ps) {',
  '            if (!argument.empty() && p.language != argument) continue;',
  '            std::cout << domain::format_pattern(p) << "\\n";',
  '            if (++shown >= 60) {',
  '                std::cout << "  ... (" << ps.size() << " en total)\\n";',
  '                break;',
  '            }',
  '        }',
  '        return 0;',
  '    }',
  '',
  '    if (command == "generate") {',
  '        const auto words = split_words(argument);',
  '        if (words.empty()) {',
  '            std::cerr << "error: generate requiere <lenguaje> <intención...>\\n";',
  '            return 2;',
  '        }',
  '        const std::string language = words[0];',
  '        std::ostringstream intent;',
  '        for (std::size_t k = 1; k < words.size(); ++k) {',
  '            if (k > 1) intent << " ";',
  '            intent << words[k];',
  '        }',
  '        const auto result = nexus.generate_code(intent.str(), domain::Competence::Abstract,',
  '                                                language, {});',
  '        if (!result.ok) {',
  '            std::cout << "no se pudo generar: " << result.reason << "\\n";',
  '            return 1;',
  '        }',
  '        std::cout << domain::CodeSynthesizer::explain(result.best) << "\\n";',
  '        std::cout << "\\n" << result.best.code << "\\n";',
  '        if (!result.alternatives.empty()) {',
  '            std::cout << "\\nalternativas: " << result.alternatives.size() << "\\n";',
  '        }',
  '        return 0;',
  '    }',
  '',
  '    if (command == "diagnose") {',
  '        std::string text = argument;',
  '        if (text.empty()) {',
  '            std::stringstream buffer;',
  '            buffer << std::cin.rdbuf();',
  '            text = buffer.str();',
  '        }',
  '        const auto found = nexus.diagnose(text);',
  '        if (found.empty()) {',
  '            std::cout << "sin patrones de error reconocidos\\n";',
  '            return 0;',
  '        }',
  '        for (const auto& e : found) std::cout << domain::format_error(e) << "\\n";',
  '        return 0;',
  '    }',
  '',
  '    if (command == "learn-path") {',
  '        if (argument.empty()) {',
  '            std::cerr << "error: learn-path requiere un concepto\\n";',
  '            return 2;',
  '        }',
  '        const auto path = nexus.learning_path(argument);',
  '        if (path.empty()) {',
  '            std::cout << "sin prerequisitos (o concepto desconocido)\\n";',
  '            return 0;',
  '        }',
  '        std::cout << "para entender " << argument << ", en orden:\\n";',
  '        for (std::size_t k = 0; k < path.size(); ++k) {',
  '            std::cout << "  " << (k + 1) << ". " << path[k] << "\\n";',
  '        }',
  '        return 0;',
  '    }',
  '',
  '    if (command == "learn-gaps") {',
  '        if (argument.empty()) {',
  '            std::cerr << "error: learn-gaps requiere un concepto\\n";',
  '            return 2;',
  '        }',
  '        const auto gaps = nexus.learning_gaps(argument);',
  '        if (gaps.empty()) {',
  '            std::cout << "nada falta para " << argument << "\\n";',
  '            return 0;',
  '        }',
  '        std::cout << "falta antes de " << argument << ":\\n";',
  '        for (const auto& g : gaps) std::cout << "  - " << g << "\\n";',
  '        return 0;',
  '    }',
  '',
  '    if (command == "domain") {',
  '        std::cout << nexus.domain_summary();',
  '        return 0;',
  '    }',
  '',
];

lines.splice(idx, 0, ...block);
text = lines.join('\n');

const helpAnchor =
  '        "  correct <entrada> => <bien> registra una corrección del usuario\\n"';
const helpExtra = [
  helpAnchor,
  '        "  ingest <proyecto> <ruta>  ingiere un proyecto como corpus\\n"',
  '        "  patterns [lenguaje]  lista los patrones aprendidos\\n"',
  '        "  generate <leng> <intencion>  genera código desde el corpus\\n"',
  '        "  diagnose [log]       diagnostica errores de build/typecheck\\n"',
  '        "  learn-path <concepto>  orden de aprendizaje\\n"',
  '        "  learn-gaps <concepto>  qué falta antes\\n"',
  '        "  domain               resumen del conocimiento de dominio\\n"',
].join('\n');

if (!text.includes(helpAnchor)) {
  console.error('help anchor no encontrado');
  process.exit(1);
}
text = text.replace(helpAnchor, helpExtra);

fs.writeFileSync(path, text);
console.log('OK. lineas ahora:', text.split('\n').length);
