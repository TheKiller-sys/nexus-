#include "concept_model/recognizer.hpp"

#include <algorithm>
#include <sstream>

namespace nexus::concept_model {

bool Instance::has_filler(const std::string& role) const {
    auto it = role_fillers.find(role);
    return it != role_fillers.end() && !it->second.empty();
}

const std::vector<ConceptId>* Instance::fillers(const std::string& role) const {
    auto it = role_fillers.find(role);
    if (it == role_fillers.end()) return nullptr;
    return &it->second;
}

bool Instance::has_edge(ConceptId from, ConceptId to, const std::string& kind) const {
    for (const auto& e : edges) {
        if (e.from == from && e.to == to && e.relation_kind == kind) return true;
    }
    return false;
}

bool Instance::satisfies(const std::string& predicate) const {
    return std::find(satisfied_predicates.begin(), satisfied_predicates.end(), predicate) !=
           satisfied_predicates.end();
}

const char* to_string(MatchResult r) noexcept {
    switch (r) {
        case MatchResult::Match: return "match";
        case MatchResult::Reject: return "reject";
        case MatchResult::Abstain: return "abstain";
    }
    return "abstain";
}

const char* to_string(AbstainReason r) noexcept {
    switch (r) {
        case AbstainReason::None: return "none";
        case AbstainReason::NoEvidence: return "no_evidence";
        case AbstainReason::Undecidable: return "undecidable";
        case AbstainReason::NoResources: return "no_resources";
        case AbstainReason::OutOfDomain: return "out_of_domain";
    }
    return "none";
}

Recognizer::Recognizer(ConceptSchema schema) : schema_(std::move(schema)) {}

namespace {

bool kind_matches(RoleType expected, ConceptKind actual) {
    switch (expected) {
        case RoleType::Any: return true;
        case RoleType::Entity: return actual == ConceptKind::Entity;
        case RoleType::Property: return actual == ConceptKind::Property;
        case RoleType::Action: return actual == ConceptKind::Action;
        case RoleType::State: return actual == ConceptKind::State;
        case RoleType::Quantity: return actual == ConceptKind::Quantity;
        case RoleType::Relation: return actual == ConceptKind::Abstract;
    }
    return true;
}

}  // namespace

RecognitionResult Recognizer::recognize(const Instance& instance) const {
    RecognitionResult out;

    if (schema_.empty()) {
        out.result = MatchResult::Abstain;
        out.reason = AbstainReason::OutOfDomain;
        out.detail = "schema has no roles";
        return out;
    }

    std::size_t attempts = 0;

    // --- Phase 1: bind required roles --------------------------------------
    // For each role we pick the first filler that is compatible with the role
    // type. If the instance provides no filler for a required role we abstain:
    // absence of information is not evidence of non-membership.
    for (const auto& role : schema_.roles()) {
        if (++attempts > budget_) {
            out.result = MatchResult::Abstain;
            out.reason = AbstainReason::NoResources;
            out.detail = "budget exhausted while binding roles";
            return out;
        }

        const std::vector<ConceptId>* candidates = instance.fillers(role.name);
        if (candidates == nullptr || candidates->empty()) {
            if (role.required) {
                out.result = MatchResult::Abstain;
                out.reason = AbstainReason::NoEvidence;
                out.detail = "required role '" + role.name + "' has no filler";
                return out;
            }
            continue;
        }

        bool bound = false;
        bool saw_unknown_kind = false;
        for (ConceptId c : *candidates) {
            auto kit = instance.kinds.find(c);
            if (kit == instance.kinds.end()) {
                // Kind unknown: cannot check a typed role. If the role is
                // untyped we can bind; otherwise we must remember we could not
                // type-check it.
                if (role.type == RoleType::Any) {
                    out.bindings[role.name] = c;
                    bound = true;
                    break;
                }
                saw_unknown_kind = true;
                continue;
            }
            if (kind_matches(role.type, kit->second)) {
                out.bindings[role.name] = c;
                bound = true;
                break;
            }
        }

        if (!bound) {
            if (saw_unknown_kind) {
                out.result = MatchResult::Abstain;
                out.reason = AbstainReason::Undecidable;
                out.detail = "role '" + role.name + "' fillers have unknown kind";
                return out;
            }
            out.result = MatchResult::Reject;
            out.reason = AbstainReason::None;
            out.failed_constraints.push_back("role_type:" + role.name);
            out.detail = "no filler of role '" + role.name + "' matches its type";
            return out;
        }
    }

    // --- Phase 2: structural relations -------------------------------------
    for (const auto& rr : schema_.role_relations()) {
        if (++attempts > budget_) {
            out.result = MatchResult::Abstain;
            out.reason = AbstainReason::NoResources;
            out.detail = "budget exhausted while checking relations";
            return out;
        }

        auto from_it = out.bindings.find(rr.from);
        auto to_it = out.bindings.find(rr.to);
        if (from_it == out.bindings.end() || to_it == out.bindings.end()) {
            // One endpoint unbound: optional roles can legitimately be absent,
            // but then the relation cannot be checked either way.
            const Role* from_role = schema_.find_role(rr.from);
            const Role* to_role = schema_.find_role(rr.to);
            bool both_optional = from_role != nullptr && to_role != nullptr &&
                                 !from_role->required && !to_role->required;
            if (both_optional) continue;
            out.result = MatchResult::Abstain;
            out.reason = AbstainReason::NoEvidence;
            out.detail = "relation endpoints unbound: " + rr.from + "->" + rr.to;
            return out;
        }

        if (!instance.has_edge(from_it->second, to_it->second, rr.relation_kind)) {
            out.result = MatchResult::Reject;
            out.reason = AbstainReason::None;
            out.failed_constraints.push_back("relation:" + rr.from + "->" + rr.to + ":" +
                                             rr.relation_kind);
            out.detail = "required relation missing: " + rr.from + "->" + rr.to + " (" +
                         rr.relation_kind + ")";
            return out;
        }
    }

    // --- Phase 3: constraints ----------------------------------------------
    for (const auto& c : schema_.constraints()) {
        if (++attempts > budget_) {
            out.result = MatchResult::Abstain;
            out.reason = AbstainReason::NoResources;
            out.detail = "budget exhausted while checking constraints";
            return out;
        }

        switch (c.kind) {
            case Constraint::Kind::DistinctFillers: {
                auto a = out.bindings.find(c.role_a);
                auto b = out.bindings.find(c.role_b);
                if (a == out.bindings.end() || b == out.bindings.end()) {
                    out.undecided_constraints.push_back(c.description);
                    break;
                }
                if (a->second == b->second) {
                    out.result = MatchResult::Reject;
                    out.reason = AbstainReason::None;
                    out.failed_constraints.push_back(c.description.empty()
                                                         ? "distinct:" + c.role_a + "," + c.role_b
                                                         : c.description);
                    out.detail = "roles '" + c.role_a + "' and '" + c.role_b +
                                 "' must have distinct fillers";
                    return out;
                }
                break;
            }
            case Constraint::Kind::TypeRestriction: {
                auto a = out.bindings.find(c.role_a);
                if (a == out.bindings.end()) {
                    out.undecided_constraints.push_back(c.description);
                    break;
                }
                auto kit = instance.kinds.find(a->second);
                if (kit == instance.kinds.end()) {
                    out.undecided_constraints.push_back(c.description);
                    break;
                }
                // relation_kind field carries the required kind label.
                ConceptKind required = ConceptKind::Entity;
                if (c.relation_kind == "property") required = ConceptKind::Property;
                else if (c.relation_kind == "action") required = ConceptKind::Action;
                else if (c.relation_kind == "state") required = ConceptKind::State;
                else if (c.relation_kind == "quantity") required = ConceptKind::Quantity;
                else if (c.relation_kind == "abstract") required = ConceptKind::Abstract;
                if (kit->second != required) {
                    out.result = MatchResult::Reject;
                    out.reason = AbstainReason::None;
                    out.failed_constraints.push_back(c.description.empty()
                                                         ? "type:" + c.role_a
                                                         : c.description);
                    out.detail = "role '" + c.role_a + "' filler has wrong kind";
                    return out;
                }
                break;
            }
            case Constraint::Kind::RelationRequired: {
                auto a = out.bindings.find(c.role_a);
                auto b = out.bindings.find(c.role_b);
                if (a == out.bindings.end() || b == out.bindings.end()) {
                    out.undecided_constraints.push_back(c.description);
                    break;
                }
                if (!instance.has_edge(a->second, b->second, c.relation_kind)) {
                    out.result = MatchResult::Reject;
                    out.reason = AbstainReason::None;
                    out.failed_constraints.push_back(c.description.empty()
                                                         ? "relreq:" + c.role_a + "->" + c.role_b
                                                         : c.description);
                    out.detail = "required relation constraint violated";
                    return out;
                }
                break;
            }
            case Constraint::Kind::Custom: {
                if (c.predicate_name.empty()) {
                    out.undecided_constraints.push_back(c.description);
                    break;
                }
                if (!instance.satisfies(c.predicate_name)) {
                    // Not satisfied is not the same as violated: the caller may
                    // simply not have evaluated the predicate.
                    out.undecided_constraints.push_back(
                        c.description.empty() ? c.predicate_name : c.description);
                    break;
                }
                break;
            }
        }
    }

    // --- Verdict ------------------------------------------------------------
    if (!out.undecided_constraints.empty()) {
        out.result = MatchResult::Abstain;
        out.reason = AbstainReason::Undecidable;
        out.detail = "constraints could not be evaluated";
        return out;
    }

    out.result = MatchResult::Match;
    out.reason = AbstainReason::None;
    // Confidence reflects how much of the schema was actually checked, not how
    // many times we saw the instance.
    const std::size_t total = schema_.role_count() + schema_.role_relations().size() +
                              schema_.constraints().size();
    out.confidence = total == 0 ? 0.5
                                : static_cast<double>(schema_.required_role_count()) /
                                      static_cast<double>(schema_.role_count());
    out.detail = "all required roles bound and all constraints satisfied";
    return out;
}

std::string Recognizer::to_string() const {
    std::ostringstream os;
    os << "recognizer\n";
    os << "budget=" << budget_ << "\n";
    os << schema_.to_string();
    return os.str();
}

std::optional<Recognizer> Recognizer::from_string(const std::string& s) {
    std::istringstream is(s);
    std::string line;
    if (!std::getline(is, line) || line != "recognizer") return std::nullopt;

    std::size_t budget = 4096;
    std::string rest;
    bool got_budget = false;
    while (std::getline(is, line)) {
        if (line.rfind("budget=", 0) == 0) {
            try {
                budget = static_cast<std::size_t>(std::stoull(line.substr(7)));
            } catch (...) {
                return std::nullopt;
            }
            got_budget = true;
        } else {
            rest += line;
            rest += '\n';
        }
    }
    if (!got_budget) return std::nullopt;

    auto schema = ConceptSchema::from_string(rest);
    if (!schema) return std::nullopt;

    Recognizer r(std::move(*schema));
    r.set_budget(budget);
    return r;
}

}  // namespace nexus::concept_model
