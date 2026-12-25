#include "concept_model/boundary.hpp"

#include "infrastructure/clock.hpp"

#include <sstream>

namespace nexus::concept_model {

const char* to_string(BoundaryKind k) noexcept {
    switch (k) {
        case BoundaryKind::Exception: return "exception";
        case BoundaryKind::Counterexample: return "counterexample";
        case BoundaryKind::LimitCondition: return "limit_condition";
        case BoundaryKind::UnknownRegion: return "unknown_region";
    }
    return "exception";
}

void Boundary::add(BoundaryItem item) {
    if (item.recordedAtMs == 0) item.recordedAtMs = nexus::now_ms();
    items_.push_back(std::move(item));
}

std::vector<BoundaryItem> Boundary::of_kind(BoundaryKind kind) const {
    std::vector<BoundaryItem> out;
    for (const auto& i : items_) {
        if (i.kind == kind) out.push_back(i);
    }
    return out;
}

std::size_t Boundary::counterexample_count() const {
    std::size_t n = 0;
    for (const auto& i : items_) {
        if (i.kind == BoundaryKind::Counterexample) ++n;
    }
    return n;
}

void Boundary::set_domain(std::string domain_description) {
    domain_ = std::move(domain_description);
}

void Boundary::record_search(bool exhausted, std::size_t candidates_examined) {
    has_been_searched_ = true;
    search_exhausted_ = exhausted;
    candidates_examined_ = candidates_examined;
}

std::string Boundary::to_string() const {
    std::ostringstream os;
    os << "boundary\n";
    os << "domain=" << domain_ << "\n";
    os << "searched=" << (has_been_searched_ ? 1 : 0) << "\n";
    os << "exhausted=" << (search_exhausted_ ? 1 : 0) << "\n";
    os << "examined=" << candidates_examined_ << "\n";
    for (const auto& i : items_) {
        os << "item=" << nexus::concept_model::to_string(i.kind) << ';' << i.severity << ';'
           << i.description << "\n";
        for (ConceptId c : i.instances) os << "instance=" << c.value() << "\n";
    }
    return os.str();
}

std::optional<Boundary> Boundary::from_string(const std::string& s) {
    std::istringstream is(s);
    std::string line;
    if (!std::getline(is, line) || line != "boundary") return std::nullopt;

    Boundary b;
    BoundaryItem* current = nullptr;
    while (std::getline(is, line)) {
        if (line.rfind("domain=", 0) == 0) {
            b.domain_ = line.substr(7);
        } else if (line.rfind("searched=", 0) == 0) {
            b.has_been_searched_ = line.substr(9) == "1";
        } else if (line.rfind("exhausted=", 0) == 0) {
            b.search_exhausted_ = line.substr(10) == "1";
        } else if (line.rfind("examined=", 0) == 0) {
            try {
                b.candidates_examined_ = static_cast<std::size_t>(std::stoull(line.substr(9)));
            } catch (...) {
                return std::nullopt;
            }
        } else if (line.rfind("item=", 0) == 0) {
            std::string body = line.substr(5);
            std::size_t a = body.find(';');
            std::size_t c = a == std::string::npos ? std::string::npos : body.find(';', a + 1);
            if (a == std::string::npos || c == std::string::npos) return std::nullopt;
            BoundaryItem item;
            std::string k = body.substr(0, a);
            if (k == "exception") item.kind = BoundaryKind::Exception;
            else if (k == "counterexample") item.kind = BoundaryKind::Counterexample;
            else if (k == "limit_condition") item.kind = BoundaryKind::LimitCondition;
            else item.kind = BoundaryKind::UnknownRegion;
            try {
                item.severity = std::stod(body.substr(a + 1, c - a - 1));
            } catch (...) {
                return std::nullopt;
            }
            item.description = body.substr(c + 1);
            b.items_.push_back(std::move(item));
            current = &b.items_.back();
        } else if (line.rfind("instance=", 0) == 0) {
            if (current == nullptr) return std::nullopt;
            try {
                current->instances.push_back(ConceptId{std::stoull(line.substr(9))});
            } catch (...) {
                return std::nullopt;
            }
        }
    }
    return b;
}

}  // namespace nexus::concept_model
