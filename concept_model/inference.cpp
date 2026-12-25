#include "concept_model/inference.hpp"

#include "concept_model/recognizer.hpp"

#include <sstream>

namespace nexus::concept_model {

const char* to_string(InferenceOutcome o) noexcept {
    switch (o) {
        case InferenceOutcome::Derived: return "derived";
        case InferenceOutcome::Hypothesis: return "hypothesis";
        case InferenceOutcome::Unknown: return "unknown";
        case InferenceOutcome::Inapplicable: return "inapplicable";
    }
    return "unknown";
}

InferenceRule InferenceRule::create(std::string name) {
    InferenceRule r;
    r.name_ = std::move(name);
    return r;
}

void InferenceRule::require_bound_role(std::string role) {
    pre_.bound_roles.push_back(std::move(role));
}

void InferenceRule::require_relation(std::string from_role,
                                     std::string to_role,
                                     std::string relation_kind) {
    pre_.relations.push_back(
        Preconditions::RelationReq{std::move(from_role), std::move(to_role), std::move(relation_kind)});
}

void InferenceRule::require_predicate(std::string predicate) {
    pre_.predicates.push_back(std::move(predicate));
}

void InferenceRule::set_consequence(std::string predicate, std::string justification) {
    consequence_predicate_ = std::move(predicate);
    consequence_justification_ = std::move(justification);
}

void InferenceRule::set_consequence_subjects(std::vector<std::string> roles) {
    consequence_subjects_ = std::move(roles);
}

Consequence InferenceRule::apply(const RecognitionResult& recognition,
                                 const Instance& instance) const {
    Consequence out;
    out.predicate = consequence_predicate_;
    out.justification = consequence_justification_;

    // Gate: the rule only fires when the schema matched, unless explicitly
    // configured otherwise. Firing on abstention would be guessing.
    if (pre_.require_match && !recognition.matched()) {
        out.outcome = InferenceOutcome::Inapplicable;
        out.justification = "schema did not match; rule did not fire";
        return out;
    }

    // Preconditions on bound roles.
    for (const auto& role : pre_.bound_roles) {
        if (recognition.bindings.find(role) == recognition.bindings.end()) {
            out.outcome = InferenceOutcome::Inapplicable;
            out.justification = "required role '" + role + "' not bound";
            return out;
        }
        out.conditions_used.push_back("bound:" + role);
    }

    // Preconditions on relations.
    for (const auto& req : pre_.relations) {
        auto from_it = recognition.bindings.find(req.from_role);
        auto to_it = recognition.bindings.find(req.to_role);
        if (from_it == recognition.bindings.end() || to_it == recognition.bindings.end()) {
            out.outcome = InferenceOutcome::Inapplicable;
            out.justification = "relation precondition has unbound endpoint";
            return out;
        }
        if (!instance.has_edge(from_it->second, to_it->second, req.relation_kind)) {
            out.outcome = InferenceOutcome::Inapplicable;
            out.justification = "required relation absent: " + req.from_role + "->" + req.to_role;
            return out;
        }
        out.conditions_used.push_back("relation:" + req.from_role + "->" + req.to_role + ":" +
                                      req.relation_kind);
    }

    // Preconditions on predicates.
    for (const auto& p : pre_.predicates) {
        if (!instance.satisfies(p)) {
            // Predicate not asserted. We cannot tell whether it is false or
            // merely unevaluated, so the rule reports Unknown, not Derived.
            out.outcome = InferenceOutcome::Unknown;
            out.justification = "predicate '" + p + "' not asserted by the instance";
            return out;
        }
        out.conditions_used.push_back("predicate:" + p);
    }

    // All preconditions met: the consequence is derived.
    for (const auto& role : consequence_subjects_) {
        auto it = recognition.bindings.find(role);
        if (it != recognition.bindings.end()) out.about.push_back(it->second);
    }
    out.outcome = InferenceOutcome::Derived;
    return out;
}

std::string InferenceRule::to_string() const {
    std::ostringstream os;
    os << "rule\n";
    os << "name=" << name_ << "\n";
    os << "desc=" << description_ << "\n";
    for (const auto& r : pre_.bound_roles) os << "preq_role=" << r << "\n";
    for (const auto& r : pre_.relations) {
        os << "preq_rel=" << r.from_role << ';' << r.to_role << ';' << r.relation_kind << "\n";
    }
    for (const auto& p : pre_.predicates) os << "preq_pred=" << p << "\n";
    os << "require_match=" << (pre_.require_match ? 1 : 0) << "\n";
    os << "conseq=" << consequence_predicate_ << "\n";
    os << "just=" << consequence_justification_ << "\n";
    for (const auto& s : consequence_subjects_) os << "subject=" << s << "\n";
    return os.str();
}

std::optional<InferenceRule> InferenceRule::from_string(const std::string& s) {
    std::istringstream is(s);
    std::string line;
    if (!std::getline(is, line) || line != "rule") return std::nullopt;

    InferenceRule r;
    while (std::getline(is, line)) {
        auto starts = [&](const char* p) { return line.rfind(p, 0) == 0; };
        if (starts("name=")) {
            r.name_ = line.substr(5);
        } else if (starts("desc=")) {
            r.description_ = line.substr(5);
        } else if (starts("preq_role=")) {
            r.pre_.bound_roles.push_back(line.substr(10));
        } else if (starts("preq_rel=")) {
            std::string body = line.substr(9);
            std::size_t a = body.find(';');
            std::size_t b = a == std::string::npos ? std::string::npos : body.find(';', a + 1);
            if (a == std::string::npos || b == std::string::npos) return std::nullopt;
            r.pre_.relations.push_back(Preconditions::RelationReq{
                body.substr(0, a), body.substr(a + 1, b - a - 1), body.substr(b + 1)});
        } else if (starts("preq_pred=")) {
            r.pre_.predicates.push_back(line.substr(10));
        } else if (starts("require_match=")) {
            r.pre_.require_match = line.substr(14) == "1";
        } else if (starts("conseq=")) {
            r.consequence_predicate_ = line.substr(7);
        } else if (starts("just=")) {
            r.consequence_justification_ = line.substr(5);
        } else if (starts("subject=")) {
            r.consequence_subjects_.push_back(line.substr(8));
        }
    }
    if (r.name_.empty()) return std::nullopt;
    return r;
}

void InferenceSet::add(InferenceRule rule) {
    rules_.push_back(std::move(rule));
}

std::vector<Consequence> InferenceSet::derive(const RecognitionResult& recognition,
                                              const Instance& instance) const {
    std::vector<Consequence> out;
    out.reserve(rules_.size());
    for (const auto& r : rules_) {
        Consequence c = r.apply(recognition, instance);
        if (c.outcome != InferenceOutcome::Inapplicable) {
            out.push_back(std::move(c));
        }
    }
    return out;
}

std::string InferenceSet::to_string() const {
    std::ostringstream os;
    os << "inference_set\n";
    os << "count=" << rules_.size() << "\n";
    for (const auto& r : rules_) os << r.to_string();
    return os.str();
}

std::optional<InferenceSet> InferenceSet::from_string(const std::string& s) {
    std::istringstream is(s);
    std::string line;
    if (!std::getline(is, line) || line != "inference_set") return std::nullopt;
    if (!std::getline(is, line) || line.rfind("count=", 0) != 0) return std::nullopt;

    InferenceSet set;
    std::string current;
    bool in_rule = false;
    while (std::getline(is, line)) {
        if (line == "rule") {
            if (in_rule) {
                auto r = InferenceRule::from_string(current);
                if (!r) return std::nullopt;
                set.rules_.push_back(std::move(*r));
                current.clear();
            }
            in_rule = true;
            current = "rule\n";
        } else if (in_rule) {
            current += line;
            current += '\n';
        }
    }
    if (in_rule) {
        auto r = InferenceRule::from_string(current);
        if (!r) return std::nullopt;
        set.rules_.push_back(std::move(*r));
    }
    return set;
}

}  // namespace nexus::concept_model
