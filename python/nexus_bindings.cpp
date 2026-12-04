#include "core/nexus.hpp"
#include "infrastructure/config.hpp"

#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

namespace py = pybind11;
using namespace nexus;

PYBIND11_MODULE(nexus_py, m) {
    m.doc() = "NEXUS Alpha — arquitectura de inteligencia sintética";

    py::class_<Config>(m, "Config")
        .def(py::init<>())
        .def_static("default", &default_config)
        .def_static("from_file", &Config::from_file)
        .def_static("from_string", &Config::from_string)
        .def("set", &Config::set)
        .def("get_string", &Config::get_string)
        .def("get_int", &Config::get_int)
        .def("get_double", &Config::get_double)
        .def("get_bool", &Config::get_bool);

    py::class_<Concept>(m, "Concept")
        .def_property_readonly("id", [](const Concept& c) { return c.id().value(); })
        .def_property_readonly("name", &Concept::name)
        .def_property_readonly("canonical", &Concept::canonical)
        .def_property_readonly("kind",
                               [](const Concept& c) { return std::string(to_string(c.kind())); })
        .def_property_readonly("confidence", [](const Concept& c) { return c.confidence().value; })
        .def("__repr__", &Concept::to_string);

    py::class_<Relation>(m, "Relation")
        .def_property_readonly("id", [](const Relation& r) { return r.id().value(); })
        .def_property_readonly("from_id", [](const Relation& r) { return r.from().value(); })
        .def_property_readonly("to_id", [](const Relation& r) { return r.to().value(); })
        .def_property_readonly("kind",
                               [](const Relation& r) { return std::string(to_string(r.kind())); })
        .def_property_readonly("label", &Relation::label)
        .def("__repr__", &Relation::to_string);

    py::class_<Hypothesis>(m, "Hypothesis")
        .def_property_readonly("id", [](const Hypothesis& h) { return h.id().value(); })
        .def_property_readonly("statement", &Hypothesis::statement)
        .def_property_readonly("status",
                               [](const Hypothesis& h) { return std::string(h.status_name()); })
        .def_property_readonly("confidence", [](const Hypothesis& h) { return h.confidence().value; })
        .def_property_readonly("novelty", &Hypothesis::novelty)
        .def("score", &Hypothesis::score)
        .def("__repr__", &Hypothesis::to_string);

    py::class_<SemanticFrame>(m, "SemanticFrame")
        .def_readonly("source", &SemanticFrame::source)
        .def_property_readonly("intent",
                               [](const SemanticFrame& f) { return std::string(to_string(f.intent)); })
        .def_readonly("intent_confidence", &SemanticFrame::intentConfidence)
        .def_readonly("negated", &SemanticFrame::negated)
        .def_readonly("ambiguity", &SemanticFrame::ambiguity)
        .def("__repr__", &SemanticFrame::to_string);

    py::class_<Inference>(m, "Inference")
        .def_property_readonly("mode",
                               [](const Inference& i) { return std::string(i.mode_name()); })
        .def_readonly("rule", &Inference::rule)
        .def_readonly("confidence", &Inference::confidence)
        .def_readonly("explanation", &Inference::explanation)
        .def_property_readonly("conclusion_id",
                               [](const Inference& i) { return i.conclusion.value(); });

    py::class_<Thought>(m, "Thought")
        .def_readonly("content", &Thought::content)
        .def_readonly("confidence", &Thought::confidence)
        .def_readonly("uncertainty", &Thought::uncertainty)
        .def_readonly("contested", &Thought::contested)
        .def_readonly("inferences", &Thought::inferences)
        .def_readonly("notes", &Thought::notes)
        .def("__repr__", &Thought::to_string);

    py::class_<Prediction>(m, "Prediction")
        .def_readonly("statement", &Prediction::statement)
        .def_readonly("probability", &Prediction::probability)
        .def_readonly("uncertainty", &Prediction::uncertainty)
        .def_readonly("rationale", &Prediction::rationale);

    py::class_<Response>(m, "Response")
        .def_readonly("text", &Response::text)
        .def_readonly("frame", &Response::frame)
        .def_readonly("thought", &Response::thought)
        .def_readonly("elapsed_ms", &Response::elapsedMs)
        .def_readonly("trace", &Response::trace)
        .def_property_readonly("shape",
                               [](const Response& r) { return std::string(to_string(r.shape)); });

    py::class_<Nexus>(m, "Nexus")
        .def(py::init<>())
        .def(py::init<Config>())
        .def("learn", &Nexus::learn)
        .def("respond", &Nexus::respond)
        .def("query", &Nexus::query)
        .def("discover", &Nexus::discover, py::arg("limit") = 5)
        .def("evolve", &Nexus::evolve)
        .def("save", &Nexus::save)
        .def("load", &Nexus::load)
        .def("turns", &Nexus::turns)
        .def("concept_count", [](Nexus& n) { return n.atoms().concept_count(); })
        .def("relation_count", [](Nexus& n) { return n.atoms().relation_count(); })
        .def("health_summary", [](Nexus& n) { return n.health().summary; })
        .def("find_concept", [](Nexus& n, const std::string& name) -> py::object {
            const Concept* c = n.atoms().find_by_canonical(canonicalize(name));
            if (!c) return py::none();
            return py::cast(*c);
        });
}
