#include "domain_knowledge/domain_ontology.hpp"

#include <algorithm>
#include <functional>
#include <set>

namespace nexus::domain {

namespace {

DomainConcept mk(const std::string& id, const std::string& display, int level,
                 Competence comp, std::vector<std::string> prereqs,
                 std::vector<std::string> contrasts = {}, std::string note = {}) {
    DomainConcept c;
    c.id = id;
    c.display = display;
    c.level = level;
    c.competence = comp;
    c.prereqs = std::move(prereqs);
    c.contrasts = std::move(contrasts);
    c.note = std::move(note);
    return c;
}

}  // namespace

void DomainOntology::add(const DomainConcept& c) {
    for (auto& existing : concepts_) {
        if (existing.id == c.id) {
            existing = c;
            return;
        }
    }
    concepts_.push_back(c);
}

bool DomainOntology::has(const std::string& id) const {
    return find(id) != nullptr;
}

const DomainConcept* DomainOntology::find(const std::string& id) const {
    for (const auto& c : concepts_) {
        if (c.id == id) return &c;
    }
    return nullptr;
}

void DomainOntology::dfs_path(const std::string& id, std::vector<std::string>& out,
                              std::vector<std::string>& visiting) const {
    if (std::find(visiting.begin(), visiting.end(), id) != visiting.end()) return;
    if (std::find(out.begin(), out.end(), id) != out.end()) return;
    visiting.push_back(id);
    const DomainConcept* c = find(id);
    if (c) {
        for (const auto& r : c->prereqs) dfs_path(r, out, visiting);
    }
    visiting.pop_back();
    if (std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
}

std::vector<std::string> DomainOntology::learning_path(const std::string& target) const {
    std::vector<std::string> out;
    std::vector<std::string> visiting;
    dfs_path(target, out, visiting);
    // El target va al final; lo quitamos del path (es el objetivo, no un paso).
    out.erase(std::remove(out.begin(), out.end(), target), out.end());
    return out;
}

std::vector<std::string> DomainOntology::gaps(
    const std::string& target, const std::vector<std::string>& known) const {
    std::vector<std::string> path = learning_path(target);
    std::vector<std::string> out;
    for (const auto& p : path) {
        if (std::find(known.begin(), known.end(), p) == known.end()) out.push_back(p);
    }
    return out;
}

std::vector<std::string> DomainOntology::at_level(int level) const {
    std::vector<std::string> out;
    for (const auto& c : concepts_) {
        if (c.level == level) out.push_back(c.id);
    }
    std::sort(out.begin(), out.end());
    return out;
}

DomainAudit DomainOntology::audit() const {
    DomainAudit a;

    // Prereqs inexistentes y huérfanos.
    for (const auto& c : concepts_) {
        for (const auto& r : c.prereqs) {
            if (!has(r)) {
                a.missing_prereqs.push_back(c.id + " -> " + r);
                a.ok = false;
            }
        }
        if (c.level > 1 && c.prereqs.empty()) {
            a.orphans.push_back(c.id);
            a.ok = false;
        }
    }

    // Ciclos: DFS con marca de color.
    std::set<std::string> done;
    std::vector<std::string> stack;
    std::function<void(const std::string&)> visit = [&](const std::string& id) {
        if (done.count(id)) return;
        if (std::find(stack.begin(), stack.end(), id) != stack.end()) {
            std::string cycle;
            for (const auto& s : stack) cycle += s + " -> ";
            cycle += id;
            a.cycles.push_back(cycle);
            a.ok = false;
            return;
        }
        stack.push_back(id);
        const DomainConcept* c = find(id);
        if (c) {
            for (const auto& r : c->prereqs) visit(r);
        }
        stack.pop_back();
        done.insert(id);
    };
    for (const auto& c : concepts_) visit(c.id);

    // Confusiones: pares que declaran contraste pero comparten prerequisitos
    // y no tienen nota aclaratoria.
    for (const auto& c : concepts_) {
        for (const auto& other : c.contrasts) {
            if (!has(other)) continue;
            if (c.note.empty()) {
                a.confusions.push_back(c.id + " <-> " + other + " (sin aclaración)");
            }
        }
    }

    return a;
}

DomainOntology DomainOntology::with_seeds() {
    DomainOntology o;

    // --- Nivel 1: fundamentos ------------------------------------------------
    o.add(mk("programa", "Programa", 1, Competence::Declare, {}));
    o.add(mk("algoritmo", "Algoritmo", 1, Competence::Control, {"programa"}));
    o.add(mk("dato", "Dato", 1, Competence::Declare, {}));
    o.add(mk("tipo", "Tipo", 1, Competence::Declare, {"dato"}));
    o.add(mk("variable", "Variable", 1, Competence::Declare, {"tipo"}));
    o.add(mk("constante", "Constante", 1, Competence::Declare, {"variable"}));
    o.add(mk("expresion", "Expresión", 1, Competence::Declare, {"dato"}));
    o.add(mk("operador", "Operador", 1, Competence::Declare, {"expresion"}));
    o.add(mk("asignacion", "Asignación", 1, Competence::Declare, {"variable"}));
    o.add(mk("sintaxis", "Sintaxis", 1, Competence::Declare, {"programa"}));
    o.add(mk("semantica", "Semántica", 1, Competence::Declare, {"sintaxis"}));
    o.add(mk("compilacion", "Compilación", 1, Competence::Organize, {"sintaxis"}));
    o.add(mk("interpretacion", "Interpretación", 1, Competence::Organize, {"sintaxis"}));
    o.add(mk("ejecucion", "Ejecución", 1, Competence::Control, {"programa"}));

    // --- Nivel 2: estructuras ------------------------------------------------
    o.add(mk("condicional", "Condicional", 2, Competence::Control, {"algoritmo"}));
    o.add(mk("bucle", "Bucle", 2, Competence::Control, {"algoritmo"}));
    o.add(mk("funcion", "Función", 2, Competence::Abstract, {"variable"}));
    o.add(mk("procedimiento", "Procedimiento", 2, Competence::Abstract, {"funcion"}));
    o.add(mk("parametro", "Parámetro", 2, Competence::Abstract, {"funcion"}));
    o.add(mk("retorno", "Valor de retorno", 2, Competence::Abstract, {"funcion"}));
    o.add(mk("recursion", "Recursión", 2, Competence::Control, {"funcion", "condicional"}));
    o.add(mk("scope", "Ámbito (scope)", 2, Competence::Organize, {"variable"}));
    o.add(mk("closure", "Closure", 2, Competence::Abstract, {"funcion", "scope"}));
    o.add(mk("orden_superior", "Función de orden superior", 2, Competence::Abstract,
             {"funcion"}));
    o.add(mk("arreglo", "Arreglo", 2, Competence::Organize, {"tipo"}));
    o.add(mk("lista", "Lista", 2, Competence::Organize, {"arreglo"}));
    o.add(mk("diccionario", "Diccionario / Hash table", 2, Competence::Organize,
             {"arreglo"}));
    o.add(mk("conjunto", "Conjunto (Set)", 2, Competence::Organize, {"diccionario"}));
    o.add(mk("pila", "Pila", 2, Competence::Organize, {"lista"}));
    o.add(mk("cola", "Cola", 2, Competence::Organize, {"lista"}));
    o.add(mk("arbol", "Árbol", 2, Competence::Organize, {"lista"}));
    o.add(mk("grafo", "Grafo", 2, Competence::Organize, {"lista"}));

    // --- Nivel 3: práctica ---------------------------------------------------
    o.add(mk("clase", "Clase", 3, Competence::Abstract, {"funcion", "tipo"}));
    o.add(mk("objeto", "Objeto", 3, Competence::Abstract, {"clase"}));
    o.add(mk("encapsulamiento", "Encapsulamiento", 3, Competence::Abstract, {"clase"}));
    o.add(mk("herencia", "Herencia", 3, Competence::Abstract, {"clase"}));
    o.add(mk("polimorfismo", "Polimorfismo", 3, Competence::Abstract, {"herencia"}));
    o.add(mk("interfaz", "Interfaz", 3, Competence::Abstract, {"clase"}));
    o.add(mk("composicion", "Composición", 3, Competence::Abstract, {"objeto"}));
    o.add(mk("modulo", "Módulo", 3, Competence::Organize, {"funcion"}));
    o.add(mk("paquete", "Paquete", 3, Competence::Organize, {"modulo"}));
    o.add(mk("dependencia", "Dependencia", 3, Competence::Organize, {"modulo"}));
    o.add(mk("acoplamiento", "Acoplamiento", 3, Competence::Organize, {"dependencia"}));
    o.add(mk("cohesion", "Cohesión", 3, Competence::Organize, {"modulo"}));
    o.add(mk("abstraccion", "Abstracción", 3, Competence::Abstract, {"funcion"}));
    o.add(mk("contrato", "Contrato", 3, Competence::Verify, {"interfaz"}));
    o.add(mk("invariante", "Invariante", 3, Competence::Verify, {"contrato"}));
    o.add(mk("precondicion", "Precondición", 3, Competence::Verify, {"contrato"}));
    o.add(mk("postcondicion", "Postcondición", 3, Competence::Verify, {"contrato"}));
    o.add(mk("efecto_secundario", "Efecto secundario", 3, Competence::Verify,
             {"funcion"}));
    o.add(mk("funcion_pura", "Función pura", 3, Competence::Verify,
             {"funcion", "efecto_secundario"}));
    o.add(mk("inmutabilidad", "Inmutabilidad", 3, Competence::Declare, {"variable"}));
    o.add(mk("idempotencia", "Idempotencia", 3, Competence::Verify,
             {"efecto_secundario"}));
    o.add(mk("excepcion", "Excepción", 3, Competence::Verify, {"condicional"}));
    o.add(mk("validacion", "Validación de datos", 3, Competence::Verify, {"condicional"}));
    o.add(mk("test_unitario", "Test unitario", 3, Competence::Verify, {"funcion"}));
    o.add(mk("mock", "Mock / Stub", 3, Competence::Verify, {"test_unitario"}));
    o.add(mk("refactorizacion", "Refactorización", 3, Competence::Organize,
             {"modulo", "test_unitario"}));
    o.add(mk("solid", "Principios SOLID", 3, Competence::Organize,
             {"cohesion", "acoplamiento"}));
    o.add(mk("patron_diseno", "Patrón de diseño", 3, Competence::Abstract,
             {"abstraccion", "solid"}));

    // --- Nivel 4: avanzado ---------------------------------------------------
    o.add(mk("complejidad", "Complejidad algorítmica", 4, Competence::Optimize,
             {"algoritmo"}));
    o.add(mk("big_o", "Notación Big O", 4, Competence::Optimize, {"complejidad"}));
    o.add(mk("complejidad_amortizada", "Complejidad amortizada", 4,
             Competence::Optimize, {"big_o"}));
    o.add(mk("localidad_cache", "Localidad de caché", 4, Competence::Optimize,
             {"arreglo"}));
    o.add(mk("búsqueda_binaria", "Búsqueda binaria", 4, Competence::Optimize,
             {"arreglo", "big_o"}));
    o.add(mk("ordenamiento", "Ordenamiento", 4, Competence::Optimize,
             {"arreglo", "big_o"}));
    o.add(mk("recorrido_grafo", "Recorrido de grafo (BFS/DFS)", 4,
             Competence::Optimize, {"grafo", "cola", "pila"}));
    o.add(mk("dijkstra", "Dijkstra", 4, Competence::Optimize,
             {"grafo", "cola", "big_o"}));
    o.add(mk("programacion_dinamica", "Programación dinámica", 4, Competence::Optimize,
             {"recursion", "arreglo"}));
    o.add(mk("backtracking", "Backtracking", 4, Competence::Control,
             {"recursion", "arbol"}));
    o.add(mk("concurrencia", "Concurrencia", 4, Competence::Concurrent, {"funcion"}));
    o.add(mk("mutex", "Mutex", 4, Competence::Concurrent, {"concurrencia"}));
    o.add(mk("deadlock", "Deadlock", 4, Competence::Concurrent, {"mutex"}));
    o.add(mk("async_await", "Async / Await", 4, Competence::Concurrent,
             {"funcion", "concurrencia"}));
    o.add(mk("promesa", "Promesa / Future", 4, Competence::Concurrent, {"async_await"}));
    o.add(mk("backpressure", "Backpressure", 4, Competence::Concurrent,
             {"concurrencia", "cola"}));
    o.add(mk("race_condition", "Race condition", 4, Competence::Concurrent,
             {"concurrencia", "mutex"}));
    o.add(mk("transaccion", "Transacción", 4, Competence::Persist, {"asignacion"}));
    o.add(mk("acid", "ACID", 4, Competence::Persist, {"transaccion"}));
    o.add(mk("indice_bd", "Índice de base de datos", 4, Competence::Persist,
             {"diccionario", "transaccion"}));
    o.add(mk("cache", "Caché", 4, Competence::Optimize, {"diccionario"}));
    o.add(mk("http", "HTTP", 4, Competence::Communicate, {"programa"}));
    o.add(mk("api_rest", "API REST", 4, Competence::Communicate, {"http"}));
    o.add(mk("autenticacion", "Autenticación", 4, Competence::Secure, {"api_rest"}));
    o.add(mk("autorizacion", "Autorización", 4, Competence::Secure, {"autenticacion"}));
    o.add(mk("cifrado", "Cifrado", 4, Competence::Secure, {"dato"}));
    o.add(mk("hashing", "Hashing", 4, Competence::Secure, {"cifrado"}));
    o.add(mk("sanitizacion", "Sanitización de entradas", 4, Competence::Secure,
             {"validacion"}));
    o.add(mk("teorema_cap", "Teorema CAP", 4, Competence::Organize, {"api_rest"}));
    o.add(mk("consistencia_eventual", "Consistencia eventual", 4, Competence::Organize,
             {"teorema_cap"}));
    o.add(mk("microservicios", "Microservicios", 4, Competence::Organize,
             {"api_rest", "modulo"}));
    o.add(mk("observabilidad", "Observabilidad", 4, Competence::Verify,
             {"api_rest", "test_unitario"}));
    o.add(mk("metaprogramacion", "Metaprogramación", 4, Competence::Abstract,
             {"abstraccion"}));
    o.add(mk("genericos", "Genéricos / Templates", 4, Competence::Abstract,
             {"tipo", "abstraccion"}));

    // --- Contrastes con aclaración (los ejes que el corpus confundía) --------
    if (auto* c = const_cast<DomainConcept*>(o.find("big_o"))) {
        c->contrasts = {"complejidad"};
        c->note = "Big O es cota superior; Omega inferior; Theta ajustada.";
    }
    o.add(mk("tipado_estatico", "Tipado estático", 3, Competence::Declare, {"tipo"},
            {"tipado_dinamico"},
            "Eje: CUÁNDO se comprueba. Ortogonal a fuerte/débil."));
    o.add(mk("tipado_dinamico", "Tipado dinámico", 3, Competence::Declare, {"tipo"},
            {"tipado_estatico"},
            "Eje: CUÁNDO se comprueba. Python es dinámico y fuerte."));
    o.add(mk("tipado_fuerte", "Tipado fuerte", 3, Competence::Declare, {"tipo"},
            {"tipado_debil"},
            "Eje: CUÁNTO se permite convertir. C es estático y débil."));
    o.add(mk("tipado_debil", "Tipado débil", 3, Competence::Declare, {"tipo"},
            {"tipado_fuerte"},
            "Eje: CUÁNTO se permite convertir. No es opuesto de dinámico."));
    o.add(mk("option", "Option / Maybe", 3, Competence::Declare, {"tipo"},
            {"null"},
            "Option es un tipo que puede no tener valor; null es un valor."));
    o.add(mk("null", "Null / None", 3, Competence::Declare, {"tipo"}, {"option"},
            "Valor ausente. No universal: Rust usa Option, C++ usa optional."));

    return o;
}

}  // namespace nexus::domain
