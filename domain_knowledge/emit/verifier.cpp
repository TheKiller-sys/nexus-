#include "domain_knowledge/emit/verifier.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

namespace nexus::domain::emit {

namespace {

// Ejecuta un comando y captura stdout+stderr. Devuelve el exit code, o -1 si
// el binario no existe.
//
// Ojo con Windows: _popen lanza "cmd.exe /c <cmd>", y cmd.exe SI arranca aunque
// el binario no exista. En ese caso devuelve 9009 ("command not found") y
// escribe el aviso en stderr. Sin detectar eso, el verificador confundiria
// "no hay interprete" con "el codigo es invalido".
bool command_missing(int rc, const std::string& output) {
    if (rc == 9009) return true;  // cmd.exe: comando no encontrado
    if (rc == 127) return true;   // POSIX: command not found
    static const char* kMarkers[] = {
        "no se reconoce como un comando",
        "is not recognized as an internal or external command",
        "command not found",
        "No such file or directory",
    };
    for (const char* m : kMarkers) {
        if (output.find(m) != std::string::npos) return true;
    }
    return false;
}

int run_command(const std::string& cmd, std::string& output) {
    output.clear();
    std::FILE* pipe = _popen(cmd.c_str(), "r");
    if (!pipe) return -1;
    std::array<char, 512> buf{};
    while (std::fgets(buf.data(), static_cast<int>(buf.size()), pipe)) {
        output += buf.data();
    }
    const int rc = _pclose(pipe);
    if (command_missing(rc, output)) return -1;
    return rc;
}

// Escribe el código a un archivo temporal y devuelve su ruta. El llamador
// debe borrarlo.
std::string write_temp(const std::string& code, const std::string& ext) {
    char tmpdir[L_tmpnam]{};
    if (!std::tmpnam(tmpdir)) return {};
    std::string path = std::string(tmpdir) + ext;
    std::ofstream out(path, std::ios::binary);
    if (!out) return {};
    out << code;
    out.close();
    return path;
}

void remove_temp(const std::string& path) {
    if (!path.empty()) std::remove(path.c_str());
}

}  // namespace

VerifyResult verify_python(const std::string& code) {
    VerifyResult r;
    const std::string path = write_temp(code, ".py");
    if (path.empty()) {
        r.detail = "no se pudo crear archivo temporal";
        return r;
    }
    std::string out;
    const std::string cmd = "python -c \"import ast,sys; ast.parse(open(r'" + path +
                            "').read())\" 2>&1";
    const int rc = run_command(cmd, out);
    remove_temp(path);
    if (rc == -1) {
        r.detail = "python no disponible en PATH";
        return r;
    }
    r.available = true;
    r.ok = (rc == 0);
    r.detail = out;
    return r;
}

VerifyResult verify_javascript(const std::string& code) {
    VerifyResult r;
    const std::string path = write_temp(code, ".js");
    if (path.empty()) {
        r.detail = "no se pudo crear archivo temporal";
        return r;
    }
    std::string out;
    const std::string cmd = "node --check \"" + path + "\" 2>&1";
    const int rc = run_command(cmd, out);
    remove_temp(path);
    if (rc == -1) {
        r.detail = "node no disponible en PATH";
        return r;
    }
    r.available = true;
    r.ok = (rc == 0);
    r.detail = out;
    return r;
}

VerifyResult verify_cpp(const std::string& code) {
    VerifyResult r;
    const std::string path = write_temp(code, ".cpp");
    if (path.empty()) {
        r.detail = "no se pudo crear archivo temporal";
        return r;
    }
    std::string out;
    const std::string cmd = "g++ -fsyntax-only -std=c++20 \"" + path + "\" 2>&1";
    const int rc = run_command(cmd, out);
    remove_temp(path);
    if (rc == -1) {
        r.detail = "g++ no disponible en PATH";
        return r;
    }
    r.available = true;
    r.ok = (rc == 0);
    r.detail = out;
    return r;
}

VerifyResult verify(const std::string& language, const std::string& code) {
    std::string l = language;
    for (char& c : l) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (l == "python" || l == "py") return verify_python(code);
    if (l == "javascript" || l == "js" || l == "typescript" || l == "ts") {
        return verify_javascript(code);
    }
    if (l == "cpp" || l == "c++") return verify_cpp(code);
    VerifyResult r;
    r.detail = "sin verificador para el lenguaje: " + language;
    return r;
}

}  // namespace nexus::domain::emit
