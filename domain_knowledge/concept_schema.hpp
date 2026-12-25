#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace nexus::domain {

// Un slot de un esquema conceptual: un campo nombrado con su valor y las
// instancias que lo ejemplifican. Los slots son lo que se generaliza; las
// instancias concretas (Python, Rust, TS) son solo evidencia.
struct SchemaSlot {
    std::string name;                    // "es_un", "propiedades", "uso_correcto"
    std::string value;                   // "lenguaje_de_programacion"
    std::vector<std::string> examples;   // instancias que lo ejemplifican
    double confidence = 1.0;
};

// Un esquema de concepto: la forma abstracta que se extrae de un ejemplo y
// que se puede proyectar a otros dominios. NO es una instancia: "Python es un
// lenguaje de programación" produce el esquema `lenguaje_de_programacion`, no
// el concepto "Python".
struct ConceptSchema {
    std::string id;                              // "lenguaje_de_programacion"
    std::string display;                         // "Lenguaje de programación"
    std::vector<SchemaSlot> slots;               // slots canónicos + libres
    std::vector<std::string> domains;            // dominios donde se observó
    std::vector<std::string> instances;          // "python", "rust", "typescript"
    std::vector<std::string> exceptions;         // "en TS, any a veces es correcto"
    std::string provenance;                      // "user_assertion", "inference"
    double confidence = 0.5;

    // Devuelve el slot por nombre, o nullptr.
    const SchemaSlot* slot(const std::string& name) const;
    SchemaSlot* slot(const std::string& name);

    // Añade o actualiza un slot. Si existe, concatena ejemplos sin duplicar.
    void set_slot(const std::string& name, const std::string& value,
                  double conf = 1.0);

    // Añade una instancia (Python, Rust...) sin duplicar.
    void add_instance(const std::string& instance);

    // Añade una excepción conocida sin duplicar.
    void add_exception(const std::string& ex);

    // Un esquema es válido si tiene `es_un` y `uso_correcto`.
    bool valid() const;

    // Recalcula la confianza a partir de instancias y excepciones.
    void recompute_confidence();
};

// Almacén de esquemas conceptuales. Es la memoria de "formas" que se pueden
// proyectar entre dominios.
class SchemaStore {
  public:
    // Añade o fusiona un esquema por id.
    void add(const ConceptSchema& s);

    const ConceptSchema* find(const std::string& id) const;
    ConceptSchema* find(const std::string& id);

    bool has(const std::string& id) const { return find(id) != nullptr; }

    const std::vector<ConceptSchema>& all() const { return schemas_; }
    std::size_t size() const { return schemas_.size(); }

    // Extrae un esquema de una frase de enseñanza + instancia.
    // Patrones reconocidos:
    //   "<X> es un <Y>"                  -> es_un = Y
    //   "se usa correctamente <C>"       -> uso_correcto = C
    //   "no aplica si <C>" / "excepto <C>" -> excepciones
    //   "tiene <C>" / "sus propiedades son <C>" -> propiedades
    static ConceptSchema from_teaching(const std::string& text,
                                       const std::string& instance);

    // Serialización propia, versionada, tolerante a líneas corruptas.
    std::string serialize() const;
    bool deserialize(const std::string& data);

  private:
    std::vector<ConceptSchema> schemas_;
};

// Formatea un esquema para consola.
std::string format_schema(const ConceptSchema& s);

}  // namespace nexus::domain
