#include "domain_knowledge/concept_schema.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace nexus::domain {

namespace {

std::string trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string lower(const std::string& s) {
    std::string out = s;
    for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) {
            out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    out.push_back(cur);
    return out;
}

// Convierte "legible, consistente y el tipado adecuado" en una lista.
std::vector<std::string> split_items(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == ',' || c == ';') {
            auto t = trim(cur);
            if (!t.empty()) out.push_back(t);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    auto t = trim(cur);
    if (!t.empty()) out.push_back(t);
    // Partir por " y " final de enumeración.
    std::vector<std::string> out2;
    for (const auto& item : out) {
        auto pos = item.find(" y ");
        if (pos != std::string::npos && pos > 0) {
            out2.push_back(trim(item.substr(0, pos)));
            out2.push_back(trim(item.substr(pos + 3)));
        } else {
            out2.push_back(item);
        }
    }
    return out2;
}

std::string slug(const std::string& s) {
    std::string out;
    bool prev_us = false;
    for (char c : lower(s)) {
        unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u)) {
            out.push_back(static_cast<char>(u));
            prev_us = false;
        } else if (!prev_us && !out.empty()) {
            out.push_back('_');
            prev_us = true;
        }
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out;
}

bool starts_with(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

std::string escape(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '|':  out += "\\p"; break;
            default:   out.push_back(c); break;
        }
    }
    return out;
}

std::string unescape(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\' || i + 1 >= s.size()) {
            out.push_back(s[i]);
            continue;
        }
        switch (s[++i]) {
            case 'n': out.push_back('\n'); break;
            case 'p': out.push_back('|'); break;
            case '\\': out.push_back('\\'); break;
            default: out.push_back(s[i]); break;
        }
    }
    return out;
}

constexpr char kListSep = '\x1f';

std::string join_list(const std::vector<std::string>& v) {
    std::string out;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i) out.push_back(kListSep);
        out += v[i];
    }
    return out;
}

std::vector<std::string> split_list(const std::string& s) {
    if (s.empty()) return {};
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == kListSep) {
            out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    out.push_back(cur);
    return out;
}

}  // namespace

const SchemaSlot* ConceptSchema::slot(const std::string& name) const {
    for (const auto& s : slots) {
        if (s.name == name) return &s;
    }
    return nullptr;
}

SchemaSlot* ConceptSchema::slot(const std::string& name) {
    for (auto& s : slots) {
        if (s.name == name) return &s;
    }
    return nullptr;
}

void ConceptSchema::set_slot(const std::string& name, const std::string& value,
                             double conf) {
    if (auto* existing = slot(name)) {
        if (existing->value.empty()) {
            existing->value = value;
        } else if (existing->value.find(value) == std::string::npos) {
            existing->value += "; " + value;
        }
        existing->confidence = std::max(existing->confidence, conf);
        return;
    }
    SchemaSlot s;
    s.name = name;
    s.value = value;
    s.confidence = conf;
    slots.push_back(s);
}

void ConceptSchema::add_instance(const std::string& instance) {
    if (instance.empty()) return;
    if (std::find(instances.begin(), instances.end(), instance) == instances.end()) {
        instances.push_back(instance);
    }
}

void ConceptSchema::add_exception(const std::string& ex) {
    if (ex.empty()) return;
    if (std::find(exceptions.begin(), exceptions.end(), ex) == exceptions.end()) {
        exceptions.push_back(ex);
    }
}

bool ConceptSchema::valid() const {
    return slot("es_un") != nullptr && slot("uso_correcto") != nullptr;
}

void ConceptSchema::recompute_confidence() {
    // Base 0.6 con un esquema válido; sube con instancias, baja con excepciones.
    double base = valid() ? 0.6 : 0.3;
    double inst_bonus = std::min(0.3, 0.1 * static_cast<double>(instances.size()));
    double exc_penalty = std::min(0.3, 0.1 * static_cast<double>(exceptions.size()));
    confidence = base + inst_bonus - exc_penalty;
    if (confidence < 0.05) confidence = 0.05;
    if (confidence > 0.99) confidence = 0.99;
}

void SchemaStore::add(const ConceptSchema& s) {
    for (auto& existing : schemas_) {
        if (existing.id == s.id) {
            for (const auto& sl : s.slots) {
                existing.set_slot(sl.name, sl.value, sl.confidence);
            }
            for (const auto& inst : s.instances) existing.add_instance(inst);
            for (const auto& ex : s.exceptions) existing.add_exception(ex);
            for (const auto& d : s.domains) {
                if (std::find(existing.domains.begin(), existing.domains.end(), d) ==
                    existing.domains.end()) {
                    existing.domains.push_back(d);
                }
            }
            existing.recompute_confidence();
            return;
        }
    }
    ConceptSchema copy = s;
    copy.recompute_confidence();
    schemas_.push_back(copy);
}

const ConceptSchema* SchemaStore::find(const std::string& id) const {
    for (const auto& s : schemas_) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

ConceptSchema* SchemaStore::find(const std::string& id) {
    for (auto& s : schemas_) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

ConceptSchema SchemaStore::from_teaching(const std::string& text,
                                         const std::string& instance) {
    ConceptSchema s;
    s.provenance = "user_assertion";
    s.add_instance(instance);

    // Partir en oraciones por punto.
    auto sentences = split(text, '.');
    for (auto& raw : sentences) {
        std::string sent = trim(raw);
        if (sent.empty()) continue;
        std::string low = lower(sent);

        // "<X> es un <Y>"
        auto pos_es = low.find(" es un ");
        if (pos_es == std::string::npos) pos_es = low.find(" es una ");
        if (pos_es != std::string::npos) {
            std::size_t off = low.compare(pos_es, 7, " es una") == 0 ? 7 : 6;
            std::string y = trim(sent.substr(pos_es + off));
            s.set_slot("es_un", slug(y), 1.0);
            if (s.id.empty()) s.id = slug(y);
            if (s.display.empty()) s.display = y;
        }

        // "se usa correctamente <C>"
        auto pos_uso = low.find("se usa correctamente");
        if (pos_uso != std::string::npos) {
            std::string c = sent.substr(pos_uso + 19);
            auto when = lower(c).find("cuando");
            if (when != std::string::npos) c = c.substr(when + 6);
            auto items = split_items(trim(c));
            for (const auto& it : items) {
                if (!it.empty()) s.set_slot("uso_correcto", it, 0.9);
            }
        }

        // "no aplica si <C>" / "excepto <C>"
        auto pos_no = low.find("no aplica si ");
        if (pos_no != std::string::npos) {
            s.add_exception(trim(sent.substr(pos_no + 14)));
        }
        auto pos_exc = low.find("excepto ");
        if (pos_exc != std::string::npos) {
            s.add_exception(trim(sent.substr(pos_exc + 8)));
        }

        // "sus propiedades son <C>" / "tiene <C>"
        auto pos_prop = low.find("propiedades son ");
        if (pos_prop != std::string::npos) {
            auto items = split_items(trim(sent.substr(pos_prop + 16)));
            for (const auto& it : items) {
                if (!it.empty()) s.set_slot("propiedades", it, 0.85);
            }
        }
    }

    if (s.id.empty()) s.id = slug(instance);
    s.domains.push_back("general");
    s.recompute_confidence();
    return s;
}

std::string SchemaStore::serialize() const {
    std::ostringstream os;
    os << "NEXUS_SCHEMAS_V1\n";
    for (const auto& s : schemas_) {
        os << "S " << escape(s.id) << '|' << escape(s.display) << '|'
           << s.confidence << '|' << escape(s.provenance) << '|'
           << escape(join_list(s.domains)) << '|' << escape(join_list(s.instances))
           << '|' << escape(join_list(s.exceptions)) << '\n';
        for (const auto& sl : s.slots) {
            os << "L " << escape(sl.name) << '|' << escape(sl.value) << '|'
               << sl.confidence << '|' << escape(join_list(sl.examples)) << '\n';
        }
    }
    os << "END\n";
    return os.str();
}

bool SchemaStore::deserialize(const std::string& data) {
    std::istringstream is(data);
    std::string line;
    if (!std::getline(is, line)) return false;
    if (trim(line) != "NEXUS_SCHEMAS_V1") return false;

    schemas_.clear();
    ConceptSchema cur;
    bool have = false;

    auto flush = [&]() {
        if (have && !cur.id.empty()) add(cur);
        cur = ConceptSchema{};
        have = false;
    };

    while (std::getline(is, line)) {
        if (line.empty()) continue;
        if (line == "END") break;
        if (starts_with(line, "S ")) {
            flush();
            auto f = split(line.substr(2), '|');
            if (f.size() < 7) continue;
            cur.id = unescape(f[0]);
            cur.display = unescape(f[1]);
            cur.confidence = std::atof(f[2].c_str());
            cur.provenance = unescape(f[3]);
            cur.domains = split_list(unescape(f[4]));
            cur.instances = split_list(unescape(f[5]));
            cur.exceptions = split_list(unescape(f[6]));
            have = true;
        } else if (starts_with(line, "L ") && have) {
            auto f = split(line.substr(2), '|');
            if (f.size() < 4) continue;
            SchemaSlot sl;
            sl.name = unescape(f[0]);
            sl.value = unescape(f[1]);
            sl.confidence = std::atof(f[2].c_str());
            sl.examples = split_list(unescape(f[3]));
            cur.slots.push_back(sl);
        }
    }
    flush();
    return true;
}

std::string format_schema(const ConceptSchema& s) {
    std::ostringstream os;
    os << (s.display.empty() ? s.id : s.display);
    os << " [" << s.id << "]  confianza=" << s.confidence << "\n";
    for (const auto& sl : s.slots) {
        os << "  " << sl.name << ": " << sl.value << "\n";
    }
    if (!s.instances.empty()) {
        os << "  instancias:";
        for (const auto& i : s.instances) os << ' ' << i;
        os << "\n";
    }
    if (!s.exceptions.empty()) {
        os << "  excepciones:\n";
        for (const auto& e : s.exceptions) os << "    - " << e << "\n";
    }
    return os.str();
}

}  // namespace nexus::domain
