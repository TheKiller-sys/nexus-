#include "reasoning_engine/composition_solver.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace nexus::reasoning {
namespace {

using domain::composable::ComposableShape;
using domain::composable::ShapeCatalog;
using domain::composable::ShapeCategory;
using domain::composable::Binding;
using abstract::AbstractProgram;

// Une el AST de `src` al final de `dst`. Las funciones se acumulan; las
// sentencias se concatenan en orden.
void merge_into(AbstractProgram& dst, AbstractProgram&& src) {
    for (auto& f : src.functions) dst.functions.push_back(std::move(f));
    for (auto& s : src.statements) dst.statements.push_back(std::move(s));
}

// Construye el binding de un shape a partir de la intención descompuesta y el
// contexto conceptual. Solo rellena lo que la intención o el contexto aportan.
Binding build_binding(const ComposableShape& shape,
                      const DecomposedIntent& intent,
                      const ConceptualContext& ctx) {
    Binding b;

    // Números: from/to/threshold según el shape.
    if (intent.numbers.size() >= 2) {
        b["from"] = std::to_string(intent.numbers[0]);
        b["to"] = std::to_string(intent.numbers[1]);
        b["threshold"] = std::to_string(intent.numbers[1]);
    } else if (intent.numbers.size() == 1) {
        b["threshold"] = std::to_string(intent.numbers[0]);
        b["to"] = std::to_string(intent.numbers[0]);
    }

    // Detalle de select: even/odd/gt/lt.
    for (const auto& op : intent.operations) {
        if (op.kind == OperationKind::Select && !op.detail.empty()) {
            b["detail"] = op.detail;
        }
    }

    // Texto de salida condicional: lo que la intención pide imprimir.
    //
    // Sin esto, `conditional_output` materializa sus literales por defecto
    // ("positivo"/"no positivo") para CUALQUIER intención — por eso
    // "si edad >= 18 imprime adulto" imprimía "positivo". El texto debe salir
    // de la intención, no del shape.
    //
    // Cuidado: `entities` incluye el trigger del verbo ("output", "escribe") y
    // palabras que no son texto de salida. Si se toma cualquiera de ellas,
    // "escribe un servidor http con websockets" acaba imprimiendo "output" y
    // parece una solución. Solo cuentan las entidades que NO son triggers de
    // operación ni verbos conocidos.
    auto is_operation_word = [&intent](const std::string& w) {
        for (const auto& op : intent.operations) {
            if (!op.trigger.empty() && op.trigger == w) return true;
        }
        static const std::set<std::string> kVerbs = {
            "output", "input", "transform", "select", "repeat",
            "accumulate", "compare", "unknown",
        };
        return kVerbs.count(w) > 0;
    };

    if (!intent.expected_outputs.empty()) {
        b["then_text"] = intent.expected_outputs.front();
    } else {
        for (auto it = intent.entities.rbegin(); it != intent.entities.rend(); ++it) {
            if (!is_operation_word(*it)) {
                b["then_text"] = *it;
                break;
            }
        }
    }

    // Comparación: umbral y operador desde los números y el detalle.
    for (const auto& op : intent.operations) {
        if (op.kind == OperationKind::Compare && !op.detail.empty()) {
            b["op"] = op.detail;
        }
    }

    // Entidades como nombres de variable, si el shape los pide.
    if (!intent.entities.empty()) {
        const std::string& e = intent.entities.front();
        for (const auto& port : shape.inputs) {
            if (port.name == "value" || port.name == "var") b[port.name] = e;
        }
    }

    // Roles del contexto: si hay un binding de "patient" o "agent", se usa.
    for (const auto& [role, cid] : ctx.role_bindings) {
        (void)cid;
        if (role == "patient") b["value"] = role;
        if (role == "agent") b["var"] = role;
    }

    return b;
}

// Elige el shape concreto para una operación. Si hay varios de la misma
// categoría, se prefiere el que tenga más puertos satisfechos por el binding.
//
// Un shape cuyos puertos `required` no estén todos cubiertos NO es candidato:
// materializarlo produciría un programa que inventa lo que falta. Es la
// diferencia entre "este shape encaja" y "este shape es el menos malo".
const ComposableShape* pick_shape(const ShapeCatalog& catalog,
                                  ShapeCategory category,
                                  const Binding& binding) {
    const auto candidates = catalog.by_category(category);
    const ComposableShape* best = nullptr;
    std::size_t best_score = 0;
    for (const auto* c : candidates) {
        bool satisfied = true;
        std::size_t score = 0;
        for (const auto& port : c->inputs) {
            const bool has = binding.count(port.name) > 0;
            if (has) ++score;
            if (port.required && !has) {
                satisfied = false;
                break;
            }
        }
        if (!satisfied) continue;
        if (score > best_score || best == nullptr) {
            best = c;
            best_score = score;
        }
    }
    return best;
}

}  // namespace

std::vector<ShapeCategory> shape_categories_for(OperationKind kind) {
    switch (kind) {
        case OperationKind::Input:      return {ShapeCategory::Input};
        case OperationKind::Transform:  return {ShapeCategory::Transform};
        case OperationKind::Select:     return {ShapeCategory::Select};
        case OperationKind::Repeat:     return {ShapeCategory::Repeat};
        case OperationKind::Accumulate: return {ShapeCategory::Accumulate};
        case OperationKind::Output:     return {ShapeCategory::Output};
        case OperationKind::Compare:    return {ShapeCategory::Compare};
        case OperationKind::Unknown:    break;
    }
    return {};
}

CompositionResult ConceptualCompositionSolver::solve(
    const DecomposedIntent& intent,
    const ConceptualContext& context,
    const ShapeCatalog& catalog) const {

    CompositionResult result;

    if (!intent.actionable()) {
        result.reason = "la intencion no tiene operaciones reconocibles";
        return result;
    }

    // Guarda anti-falso-positivo. El motor NO debe inventar una solución para
    // una intención que no comprende.
    //
    // Ojo con el criterio: tener focales NO significa comprender. El
    // SemanticEngine crea un concepto efímero por cada palabra de contenido,
    // así que "escribe un servidor http con websockets" produce focales
    // ("servidor", "http", "websockets") sin ninguna estructura detrás.
    //
    // El criterio real es si el contexto aporta ESTRUCTURA: relaciones, reglas
    // o invariantes. Palabras sueltas no son conocimiento.
    //
    // Se rechaza cuando:
    //   a) la única operación detectada es genérica (Output/Input), Y
    //   b) el contexto no aporta ninguna relación, regla ni invariante, Y
    //   c) la intención nombra ≥2 entidades.
    //
    // Sin esta guarda, cs09 compone un if/else genérico y lo presenta como
    // solución. Declarar ignorancia es preferible a inventar.
    // El criterio real es si el contexto aporta ESTRUCTURA: relaciones
    // consolidadas, reglas o invariantes. Palabras sueltas no son conocimiento.
    //
    // Ojo: `context.relations` puede estar lleno de aristas efímeras que el
    // SemanticEngine creó al interpretar la propia frase. Por eso se consulta
    // `has_structure()`, que solo cuenta relaciones con `grounded == true`.
    //
    // Se rechaza cuando:
    //   a) la única operación detectada es genérica (Output/Input), Y
    //   b) el contexto no aporta estructura consolidada, Y
    //   c) la intención nombra ≥2 entidades.
    //
    // Sin esta guarda, cs09 compone un if/else genérico y lo presenta como
    // solución. Declarar ignorancia es preferible a inventar.
    const bool only_generic = std::all_of(
        intent.operations.begin(), intent.operations.end(), [](const DetectedOperation& op) {
            return op.kind == OperationKind::Output || op.kind == OperationKind::Input;
        });
    const bool no_structure = !context.has_structure();
    if (only_generic && no_structure && intent.entities.size() >= 2) {
        result.reason =
            "la intencion nombra entidades que no conozco y solo pide una operacion "
            "generica; no compongo sobre supuestos";
        result.rejected.push_back("faltan conceptos: " +
                                  std::to_string(intent.entities.size()) + " entidades sin resolver");
        result.rejected.push_back("relaciones efimeras: " +
                                  std::to_string(context.relations.size()) +
                                  " aristas del parser, ninguna consolidada");
        return result;
    }

    // Guarda de operación genérica sobre vocabulario desconocido.
    //
    // "escribe un servidor http con websockets" solo produce Output. El
    // descomponedor toma "servidor" como objeto del verbo y el solver lo
    // imprimiría, presentando `print("servidor")` como solución. Eso es un
    // falso positivo: no se comprendió la intención, se recicló una palabra.
    //
    // El criterio NO depende de `has_structure()` (el parser lo ensucia) ni de
    // qué palabra se elija como texto. Depende de dos hechos verificables:
    //   a) la única operación es Output/Input, Y
    //   b) ninguno de los tokens significativos era conocido antes del turno.
    //
    // "si edad >= 18 imprime adulto" no cae aquí: tiene Compare además de
    // Output, y la comparación es estructura suficiente.
    if (only_generic && context.mostly_unknown()) {
        std::string unknownList;
        for (const auto& t : context.unknown_tokens) {
            if (!unknownList.empty()) unknownList += ", ";
            unknownList += t;
        }
        result.reason =
            "la intencion solo pide una operacion generica sobre palabras que no conozco; "
            "no compongo sobre supuestos";
        result.rejected.push_back("tokens desconocidos: [" + unknownList + "]");
        return result;
    }

    // Guarda dura de desconocimiento léxico.
    //
    // La guarda anterior depende de `has_structure()`, que el parser puede
    // ensuciar: una sola relación "consolidada" creada al interpretar la frase
    // la desactiva. Esta no depende de nada que el parser controle.
    //
    // El criterio NO es "todas las palabras deben ser conocidas". Muchas
    // intenciones legítimas se resuelven con estructura pura: "lee un numero y
    // di si es positivo" no necesita conceptos en el grafo, solo Input+Compare.
    //
    // El criterio real es: ¿la cadena de shapes necesita el grafo para algo?
    // Las categorías estructurales (Input, Compare, Output, Repeat, Accumulate)
    // se materializan con números y conectores. Las demás (Transform, Select)
    // parametrizan con entidades, y ahí sí hace falta conocerlas.
    //
    // Se rechaza cuando:
    //   a) todos los tokens significativos son desconocidos, Y
    //   b) la intención no aporta números, Y
    //   c) alguna operación requiere una entidad del grafo (Transform/Select).
    //
    // Sin esta guarda, cs09 ("escribe un servidor http con websockets") compone
    // un if/else genérico y lo presenta como solución. Declarar ignorancia es
    // preferible a inventar.
    const bool needs_graph_entity = std::any_of(
        intent.operations.begin(), intent.operations.end(), [](const DetectedOperation& op) {
            return op.kind == OperationKind::Transform || op.kind == OperationKind::Select;
        });
    if (context.mostly_unknown() && intent.numbers.empty() && needs_graph_entity) {
        std::string unknownList;
        for (const auto& t : context.unknown_tokens) {
            if (!unknownList.empty()) unknownList += ", ";
            unknownList += t;
        }
        result.reason =
            "la intencion pide transformar o seleccionar sobre entidades que no conozco; "
            "no compongo sobre supuestos";
        result.rejected.push_back("tokens desconocidos: [" + unknownList + "]");
        return result;
    }

    // Evidencia: qué conceptos del grafo participaron.
    for (const auto& cid : context.focal) {
        result.evidence.push_back("focal:" + std::to_string(cid.value()));
    }

    // Construir la cadena de shapes. Se respeta el orden de las operaciones;
    // si una operación no tiene shape compatible, se registra en rejected.
    std::vector<const ComposableShape*> chain;
    std::vector<Binding> bindings;
    std::set<ShapeCategory> used;

    for (const auto& op : intent.operations) {
        if (chain.size() >= max_chain_) {
            result.rejected.push_back(
                std::string("limite de cadena alcanzado en '") + to_string(op.kind) + "'");
            break;
        }

        const auto categories = shape_categories_for(op.kind);
        if (categories.empty()) {
            result.rejected.push_back(
                std::string("operacion sin categoria: ") + to_string(op.kind));
            continue;
        }

        // Deduplicar Repeat cuando ya hay un Accumulate en la cadena: sumar un
        // rango YA recorre el rango, así que añadir además un repeat que
        // imprime cada elemento produce un programa con dos bucles solapados
        // (bug cs05: "suma los numeros del 1 al 100" imprimía la lista entera).
        if (op.kind == OperationKind::Repeat && used.count(ShapeCategory::Accumulate)) {
            result.rejected.push_back(
                "repeat redundante: accumulate ya recorre el rango");
            continue;
        }

        const ComposableShape* chosen = nullptr;
        Binding chosen_binding;
        for (auto cat : categories) {
            // Deduplicar: no meter dos shapes de la misma categoría salvo
            // que sean de tipo Output (se permite imprimir varias veces).
            if (used.count(cat) && cat != ShapeCategory::Output) {
                result.rejected.push_back(
                    std::string("categoria ya usada: ") +
                    domain::composable::to_string(cat));
                continue;
            }
            const auto in_cat = catalog.by_category(cat);
            if (in_cat.empty()) continue;
            Binding b = build_binding(*in_cat.front(), intent, context);
            const ComposableShape* s = pick_shape(catalog, cat, b);
            if (s) {
                chosen = s;
                chosen_binding = std::move(b);
                used.insert(cat);
                break;
            }
        }

        if (!chosen) {
            result.rejected.push_back(
                std::string("sin shape para operacion: ") + to_string(op.kind));
            continue;
        }

        // Verificar conexión con el anterior si hay cadena.
        if (!chain.empty()) {
            const auto check = domain::composable::can_connect(*chain.back(), *chosen);
            if (!check.ok) {
                result.rejected.push_back(
                    std::string("conexion rechazada ") + chain.back()->id +
                    " -> " + chosen->id + ": " + check.reason);
                continue;
            }
        }

        chain.push_back(chosen);
        bindings.push_back(std::move(chosen_binding));
    }

    if (chain.empty()) {
        result.reason = "ninguna operacion produjo un shape compatible";
        return result;
    }

    // Materializar y fusionar.
    AbstractProgram merged;
    for (std::size_t i = 0; i < chain.size(); ++i) {
        auto piece = chain[i]->materialize(bindings[i]);
        if (!piece) {
            result.rejected.push_back(
                std::string("materializacion fallida: ") + chain[i]->id);
            continue;
        }
        merge_into(merged, std::move(*piece));
        SolutionStep step;
        step.shape_id = chain[i]->id;
        step.category = chain[i]->category;
        step.binding = bindings[i];
        result.chain.push_back(std::move(step));
    }

    if (result.chain.empty()) {
        result.reason = "ningun shape materializo";
        return result;
    }

    // Validar el AST fusionado.
    const auto report = abstract::validate(merged);
    if (!report.ok) {
        result.reason = "el AST fusionado no valida";
        for (const auto& issue : report.issues) {
            result.rejected.push_back(issue.path + ": " + issue.message);
        }
        return result;
    }

    result.program = std::move(merged);
    result.ok = true;

    // Confianza: proporción de operaciones cubiertas por la cadena.
    const double covered = static_cast<double>(result.chain.size());
    const double total = static_cast<double>(intent.operations.size());
    result.confidence = total > 0.0 ? covered / total : 0.0;

    return result;
}

}  // namespace nexus::reasoning
