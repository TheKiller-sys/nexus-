#include "reasoning_engine/intent_decomposition.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <sstream>

namespace nexus::reasoning {
namespace {

std::string lower_copy(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

std::vector<std::string> split_words(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u)) {
            cur.push_back(static_cast<char>(std::tolower(u)));
        } else {
            if (!cur.empty()) { out.push_back(cur); cur.clear(); }
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

bool contains(const std::vector<std::string>& v, const std::string& w) {
    return std::find(v.begin(), v.end(), w) != v.end();
}

const std::set<std::string>& stopwords() {
    static const std::set<std::string> s = {
        "el","la","los","las","un","una","unos","unas","de","del","al","a",
        "que","y","o","en","con","por","para","se","su","sus","lo","le",
        "es","son","sea","ser","esta","este","estos","estas","como","mas",
        "me","te","nos","mi","tu","si","no","muy","ya","hay","haz","hazme",
        "dame","crea","crear","genera","generar","escribe","escribir",
        "programa","script","codigo","funcion","que","quiero","necesito",
        "puedes","podrias","ayuda","ayudame","por","favor",
    };
    return s;
}

}  // namespace

const char* to_string(OperationKind k) noexcept {
    switch (k) {
        case OperationKind::Input:      return "input";
        case OperationKind::Transform:  return "transform";
        case OperationKind::Select:     return "select";
        case OperationKind::Repeat:     return "repeat";
        case OperationKind::Accumulate: return "accumulate";
        case OperationKind::Output:     return "output";
        case OperationKind::Compare:    return "compare";
        case OperationKind::Unknown:    break;
    }
    return "unknown";
}

OperationKind classify_verb(const std::string& verb) noexcept {
    static const std::set<std::string> input = {
        "lee","leer","recibe","recibir","pide","pedir","entrada","ingresa",
        "ingresar","solicita","solicitar","captura","capturar",
    };
    static const std::set<std::string> transform = {
        "multiplica","multiplicar","convierte","convertir","duplica","duplicar",
        "transforma","transformar","dobla","doblar","invierte","invertir",
        "calcula","calcular","eleva","elevar",
    };
    static const std::set<std::string> select = {
        "filtra","filtrar","selecciona","seleccionar","descarta","descartar",
        "pares","impares","mayores","menores","solo","unicamente","excepto",
    };
    static const std::set<std::string> repeat = {
        "recorre","recorrer","cuenta","contar","itera","iterar","repite",
        "repetir","bucle","desde","hasta","rango","del","al",
    };
    static const std::set<std::string> accumulate = {
        "suma","sumar","acumula","acumular","total","promedio","media",
        "producto","agrega","agregar","junta","juntar",
    };
    static const std::set<std::string> output = {
        "imprime","imprimir","muestra","mostrar","devuelve","devolver",
        "escribe","escribir","salida","reporta","reportar","presenta",
    };
    static const std::set<std::string> compare = {
        "compara","comparar","si","mayor","menor","igual","distinto",
        "supera","excede",
    };

    if (input.count(verb))      return OperationKind::Input;
    if (transform.count(verb))  return OperationKind::Transform;
    if (select.count(verb))     return OperationKind::Select;
    if (repeat.count(verb))     return OperationKind::Repeat;
    if (accumulate.count(verb)) return OperationKind::Accumulate;
    if (output.count(verb))     return OperationKind::Output;
    if (compare.count(verb))    return OperationKind::Compare;
    return OperationKind::Unknown;
}

DecomposedIntent IntentDecompositionEngine::decompose(const std::string& intent) const {
    DecomposedIntent out;
    out.raw = intent;

    const std::string low = lower_copy(intent);
    const auto words = split_words(low);

    // Lenguaje objetivo.
    static const std::vector<std::pair<std::string, std::string>> langs = {
        {"javascript","javascript"},{"js","javascript"},
        {"typescript","typescript"},{"ts","typescript"},
        {"python","python"},{"py","python"},
        {"c++","cpp"},{"cpp","cpp"},
        {"rust","rust"},{"html","html"},{"aetherlang","aetherlang"},
    };
    for (const auto& [needle, lang] : langs) {
        if (contains(words, needle)) { out.language_hint = lang; break; }
    }

    // Números literales, en orden de aparición.
    {
        long long cur = 0;
        bool in_num = false;
        for (char c : intent) {
            if (std::isdigit(static_cast<unsigned char>(c))) {
                cur = cur * 10 + (c - '0');
                in_num = true;
            } else if (in_num) {
                out.numbers.push_back(cur);
                cur = 0;
                in_num = false;
            }
        }
        if (in_num) out.numbers.push_back(cur);
    }

    // Operaciones: cada palabra se clasifica; se conserva el orden y se
    // deduplica por categoría (una sola "suma" aunque aparezca dos veces).
    std::set<OperationKind> seen;
    for (const auto& w : words) {
        const auto kind = classify_verb(w);
        if (kind == OperationKind::Unknown) continue;
        if (!seen.insert(kind).second) continue;
        DetectedOperation op;
        op.kind = kind;
        op.trigger = w;
        out.operations.push_back(op);
    }

    // Detalles de operaciones: matices que no son el verbo.
    for (auto& op : out.operations) {
        if (op.kind == OperationKind::Select) {
            if (contains(words, "par") || contains(words, "pares")) op.detail = "even";
            else if (contains(words, "impar") || contains(words, "impares")) op.detail = "odd";
            else if (contains(words, "mayor") || contains(words, "mayores")) op.detail = "gt";
            else if (contains(words, "menor") || contains(words, "menores")) op.detail = "lt";
        }
        if (op.kind == OperationKind::Repeat && out.numbers.size() >= 2) {
            op.detail = "range";
        }
    }

    // Entidades: sustantivos significativos que no son verbos ni stopwords.
    for (const auto& w : words) {
        if (w.size() < 3) continue;
        if (stopwords().count(w)) continue;
        if (classify_verb(w) != OperationKind::Unknown) continue;
        if (std::find(out.entities.begin(), out.entities.end(), w) == out.entities.end()) {
            out.entities.push_back(w);
        }
    }

    // Restricciones: "no dividir entre cero", "sin repetir", "solo".
    for (std::size_t i = 0; i + 1 < words.size(); ++i) {
        if (words[i] == "no" || words[i] == "sin" || words[i] == "excepto") {
            out.constraints.push_back(words[i] + " " + words[i + 1]);
        }
    }

    // Salida esperada: el OBJETO del verbo de salida, no el nombre del verbo.
    //
    // Antes se guardaba `to_string(it->kind)`, que produce "output"/"accumulate".
    // Eso no es una salida: es la etiqueta de la categoría. El solver lo tomaba
    // como texto a imprimir y "escribe un servidor http" acababa generando
    // `print("output")` — un falso positivo que parecía una solución.
    //
    // Ahora se toma la entidad que sigue al verbo de salida en la frase. Si el
    // verbo no tiene objeto ("escribe", a secas), no hay salida que declarar.
    {
        int output_pos = -1;
        for (std::size_t i = 0; i < words.size(); ++i) {
            const auto k = classify_verb(words[i]);
            if (k == OperationKind::Output || k == OperationKind::Accumulate) {
                output_pos = static_cast<int>(i);
                break;
            }
        }
        if (output_pos >= 0) {
            for (std::size_t j = static_cast<std::size_t>(output_pos) + 1; j < words.size(); ++j) {
                const std::string& w = words[j];
                if (w.size() < 3) continue;
                if (stopwords().count(w)) continue;
                if (classify_verb(w) != OperationKind::Unknown) continue;
                out.expected_outputs.push_back(w);
                break;
            }
        }
    }

    // Objetivo: reconstrucción legible con las operaciones detectadas.
    if (!out.operations.empty()) {
        std::ostringstream goal;
        for (std::size_t i = 0; i < out.operations.size(); ++i) {
            if (i) goal << " -> ";
            goal << to_string(out.operations[i].kind);
        }
        out.goal = goal.str();
    }

    // Faltantes: si no hay operaciones, la intención no es accionable.
    if (out.operations.empty()) {
        out.missing.push_back("no se reconocio ninguna operacion");
    }
    if (out.entities.empty()) {
        out.missing.push_back("no se identificaron entidades sobre las que operar");
    }

    return out;
}

}  // namespace nexus::reasoning
