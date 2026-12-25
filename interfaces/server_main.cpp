#include "acquisition/web_cycle.hpp"
#include "core/nexus.hpp"
#include "server/http_server.hpp"
#include "storage/sqlite_store.hpp"

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>

namespace {

nexus::Nexus* g_nexus = nullptr;
std::string g_statePath = "nexus_state.bin";
bool g_dirty = false;

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return data;
}

bool write_file(const std::string& path, const std::string& data) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    return out.good();
}

void persist() {
    if (!g_nexus) return;
    const std::string data = g_nexus->save();
    if (write_file(g_statePath, data)) {
        g_dirty = false;
        std::cout << "[state] guardado " << data.size() << " bytes en " << g_statePath << "\n";
    } else {
        std::cerr << "[state] no se pudo escribir " << g_statePath << "\n";
    }
    // Also mirror to SQLite: that is where the queryable copy of everything
    // learned lives (concepts, relations, rules, events, web provenance).
    const std::string dbPath = g_nexus->config().get_string("storage.sqlite_path", "data/nexus.db");
    std::string error;
    if (!g_nexus->save_sqlite(dbPath, &error)) {
        std::cerr << "[state] SQLite: " << error << "\n";
    } else {
        std::cout << "[state] SQLite actualizado: " << dbPath << "\n";
    }
}

std::string json_bool(bool v) { return v ? "true" : "false"; }

std::string build_reply_json(const nexus::Response& r) {
    std::string out = "{";
    out += "\"reply\":\"";
    out += nexus::server::json_escape(r.text);
    out += "\",";
    out += "\"epistemic\":\"";
    out += nexus::to_string(r.thought.epistemic);
    out += "\",";
    out += "\"confidence\":" + std::to_string(r.thought.confidence) + ",";
    out += "\"uncertainty\":" + std::to_string(r.thought.uncertainty) + ",";
    out += "\"elapsedMs\":" + std::to_string(r.elapsedMs) + ",";
    out += "\"concepts\":[";
    for (std::size_t i = 0; i < r.thought.concepts.size(); ++i) {
        if (i) out += ",";
        const nexus::Concept* c = g_nexus->atoms().find(r.thought.concepts[i]);
        out += "\"" + nexus::server::json_escape(c ? c->name() : std::string("?")) + "\"";
    }
    out += "]}";
    return out;
}

std::string build_learn_json(const nexus::Nexus::LearningResult& lr) {
    std::string out = "{";
    out += "\"understood\":" + json_bool(lr.understood) + ",";
    out += "\"ambiguity\":" + std::to_string(lr.ambiguity) + ",";
    out += "\"note\":\"" + nexus::server::json_escape(lr.note) + "\",";
    out += "\"concepts\":" + std::to_string(lr.concepts.size()) + ",";
    out += "\"relations\":" + std::to_string(lr.relations.size());
    out += "}";
    return out;
}

std::string build_health_json() {
    const auto h = g_nexus->health();
    std::string out = "{";
    out += "\"status\":\"ok\",";
    out += "\"version\":\"v1\",";
    out += "\"concepts\":" + std::to_string(h.concepts) + ",";
    out += "\"relations\":" + std::to_string(h.relations) + ",";
    out += "\"hypotheses\":" + std::to_string(h.hypotheses) + ",";
    out += "\"contradictions\":" + std::to_string(h.contradictions) + ",";
    out += "\"rules\":" + std::to_string(h.rules) + ",";
    out += "\"turns\":" + std::to_string(g_nexus->turns());
    out += "}";
    return out;
}

/// Decodes a query-string value (%XX and '+').
std::string url_decode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '+') {
            out.push_back(' ');
        } else if (c == '%' && i + 2 < s.size()) {
            auto hex = [](char h) -> int {
                if (h >= '0' && h <= '9') return h - '0';
                if (h >= 'a' && h <= 'f') return h - 'a' + 10;
                if (h >= 'A' && h <= 'F') return h - 'A' + 10;
                return -1;
            };
            const int hi = hex(s[i + 1]);
            const int lo = hex(s[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
            } else {
                out.push_back(c);
            }
        } else {
            out.push_back(c);
        }
    }
    return out;
}

/// Extracts one field from a query string ("a=1&b=2").
std::string query_get(const std::string& query, const std::string& key) {
    std::size_t pos = 0;
    while (pos < query.size()) {
        std::size_t amp = query.find('&', pos);
        const std::string pair = query.substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
        const std::size_t eq = pair.find('=');
        if (eq != std::string::npos && pair.substr(0, eq) == key) {
            return url_decode(pair.substr(eq + 1));
        }
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return {};
}

/// /v1/neural?concept=<nombre>&k=<n>: vecinos por similitud hipervectorial.
std::string build_neural_json(const std::string& path) {
    const std::size_t q = path.find('?');
    const std::string query = q == std::string::npos ? "" : path.substr(q + 1);
    const std::string conceptName = query_get(query, "concept");
    if (conceptName.empty()) {
        return "{\"error\":{\"code\":\"invalid_request\",\"message\":\"falta concept\"}}";
    }
    const nexus::Concept* c = g_nexus->atoms().find_by_canonical(
        nexus::canonicalize(conceptName));
    if (!c) c = g_nexus->atoms().find_by_canonical(conceptName);
    if (!c) {
        // Fall back to token search so a partial name still resolves.
        nexus::Concept* m = g_nexus->atoms_mutable().find_by_canonical(conceptName);
        if (m) c = m;
    }
    if (!c) {
        return "{\"error\":{\"code\":\"not_found\",\"message\":\"concepto no encontrado\"}}";
    }
    int k = 5;
    const std::string kStr = query_get(query, "k");
    if (!kStr.empty()) {
        try {
            k = std::stoi(kStr);
        } catch (...) {
            k = 5;
        }
    }
    if (k < 1) k = 1;
    if (k > 32) k = 32;

    const auto near = g_nexus->neural_neighbours(c->id(), static_cast<std::size_t>(k));
    std::string out = "{\"concept\":\"" + nexus::server::json_escape(c->name()) + "\",";
    out += "\"neighbours\":[";
    for (std::size_t i = 0; i < near.size(); ++i) {
        if (i) out += ",";
        const nexus::Concept* n = g_nexus->atoms().find(near[i].id);
        out += "{\"name\":\"" + nexus::server::json_escape(n ? n->name() : std::string("?")) + "\",";
        out += "\"similarity\":" + std::to_string(near[i].similarity) + "}";
    }
    out += "],\"count\":" + std::to_string(g_nexus->neural().concept_count()) + "}";
    return out;
}

std::string build_invariants_json() {
    const auto invariants = g_nexus->generalization().extract_invariants(2, 10);
    std::string out = "{\"invariants\":[";
    for (std::size_t i = 0; i < invariants.size(); ++i) {
        if (i) out += ",";
        const auto& inv = invariants[i];
        out += "{";
        out += "\"kind\":\"" + nexus::server::json_escape(inv.kind_name()) + "\",";
        out += "\"support\":" + std::to_string(inv.support) + ",";
        out += "\"confidence\":" + std::to_string(inv.confidence) + ",";
        out += "\"pattern\":\"" + nexus::server::json_escape(inv.pattern) + "\"";
        out += "}";
    }
    out += "]}";
    return out;
}

std::string build_transfer_json(const std::string& source, const std::string& target) {
    const nexus::Concept* s = g_nexus->atoms().find_by_canonical(source);
    const nexus::Concept* t = g_nexus->atoms().find_by_canonical(target);
    if (!s || !t) {
        return "{\"error\":{\"code\":\"not_found\",\"message\":\"concepto no encontrado\"}}";
    }
    const auto tr = g_nexus->generalization().transfer(s->id(), t->id());
    std::string out = "{";
    out += "\"applied\":" + json_bool(tr.applied) + ",";
    out += "\"confidence\":" + std::to_string(tr.confidence) + ",";
    out += "\"sourceStructure\":\"" + nexus::server::json_escape(tr.source_structure) + "\",";
    out += "\"fundamentalProperty\":\"" + nexus::server::json_escape(tr.fundamental_property) + "\",";
    out += "\"equivalence\":\"" + nexus::server::json_escape(tr.equivalence) + "\",";
    out += "\"differences\":\"" + nexus::server::json_escape(tr.differences) + "\",";
    out += "\"conditions\":\"" + nexus::server::json_escape(tr.conditions) + "\",";
    out += "\"limitations\":\"" + nexus::server::json_escape(tr.limitations) + "\",";
    out += "\"outcome\":\"" + nexus::server::json_escape(tr.outcome) + "\",";
    out += "\"reason\":\"" + nexus::server::json_escape(tr.reason) + "\"";
    out += "}";
    return out;
}
std::string build_synthesize_json(const std::string& intent, const std::string& language) {
    // synthesize() exige gramatica enseñada + valores. Si no hay gramatica,
    // devolvemos error explicito en vez de inventar.
    const auto result = g_nexus->synthesize(language, "", intent, {});
    std::string out = "{";
    out += "\"ok\":" + json_bool(result.ok) + ",";
    out += "\"language\":\"" + nexus::server::json_escape(language) + "\",";
    out += "\"code\":\"" + nexus::server::json_escape(result.code) + "\",";
    out += "\"reason\":\"" + nexus::server::json_escape(result.reason) + "\"";
    out += "}";
    return out;
}

std::string build_contradictions_json() {
    const auto notes = g_nexus->contradictions();
    std::string out = "{\"count\":" + std::to_string(notes.size()) + ",\"items\":[";
    for (std::size_t i = 0; i < notes.size(); ++i) {
        if (i) out += ",";
        const auto& n = notes[i];
        const nexus::Concept* prev = g_nexus->atoms().find(n.previous);
        const nexus::Concept* inc = g_nexus->atoms().find(n.incoming);
        out += "{";
        out += "\"previous\":\"" + nexus::server::json_escape(prev ? prev->name() : std::string("?")) + "\",";
        out += "\"incoming\":\"" + nexus::server::json_escape(inc ? inc->name() : std::string("?")) + "\",";
        out += "\"resolution\":\"" + nexus::server::json_escape(n.resolution) + "\",";
        out += "\"description\":\"" + nexus::server::json_escape(n.description) + "\"";
        out += "}";
    }
    out += "]}";
    return out;
}

std::string build_teach_sense_json(const std::string& word, const std::string& sense,
                                    const std::string& context) {
    if (word.empty() || sense.empty()) {
        return "{\"error\":{\"code\":\"invalid_request\",\"message\":\"word y sense son obligatorios\"}}";
    }
    g_nexus->teach_sense(word, sense, context);
    std::string out = "{";
    out += "\"ok\":true,";
    out += "\"word\":\"" + nexus::server::json_escape(word) + "\",";
    out += "\"sense\":\"" + nexus::server::json_escape(sense) + "\"";
    out += "}";
    return out;
}

nexus::server::HttpServer::Response json_ok(const std::string& body) {
    nexus::server::HttpServer::Response r;
    r.status = 200;
    r.contentType = "application/json";
    r.body = body;
    return r;
}

nexus::server::HttpServer::Response json_error(int status, const std::string& code,
                                                const std::string& message) {
    nexus::server::HttpServer::Response r;
    r.status = status;
    r.contentType = "application/json";
    r.body = "{\"error\":{\"code\":\"" + nexus::server::json_escape(code) +
             "\",\"message\":\"" + nexus::server::json_escape(message) + "\"}}";
    return r;
}

nexus::server::HttpServer::Response handle(const nexus::server::HttpServer::Request& req) {
    using Response = nexus::server::HttpServer::Response;

    if (req.method == "OPTIONS") {
        Response r;
        r.status = 200;
        r.body = "{}";
        return r;
    }

    if (req.method == "GET" && (req.path == "/" || req.path == "/index.html")) {
        Response r;
        r.contentType = "text/html; charset=utf-8";
        r.body = nexus::server::read_text_file("ui/index.html");
        if (r.body.empty()) {
            r.status = 404;
            r.contentType = "application/json";
            r.body = R"({"error":{"code":"not_found","message":"ui/index.html not found"}})";
        }
        return r;
    }

    // Health: sin version (estandar) y con version.
    if (req.method == "GET" && (req.path == "/health" || req.path == "/v1/health")) {
        return json_ok(build_health_json());
    }

    // Estado: alias sin version + canonico /v1/state.
    if (req.method == "GET" && (req.path == "/state" || req.path == "/v1/state")) {
        return json_ok(build_health_json());
    }

    if (req.method == "GET" && req.path == "/v1/contradictions") {
        return json_ok(build_contradictions_json());
    }

    if (req.method == "GET" && req.path == "/v1/generalize") {
        return json_ok(build_invariants_json());
    }

    // Sustrato neuronal: vecinos por similitud hipervectorial.
    if (req.method == "GET" && req.path.rfind("/v1/neural", 0) == 0) {
        return json_ok(build_neural_json(req.path));
    }

    if (req.method != "POST") {
        return json_error(405, "method_not_allowed", "metodo no permitido");
    }

    // Chat: alias sin version + /v1/chat.
    if (req.path == "/chat" || req.path == "/v1/chat") {
        const std::string text = nexus::server::json_get_string(req.body, "text");
        const std::string mode = nexus::server::json_get_string(req.body, "mode");
        if (text.empty()) {
            return json_error(400, "invalid_request", "text vacio");
        }
        if (mode == "learn") {
            g_dirty = true;
            return json_ok(build_learn_json(g_nexus->learn(text)));
        }
        return json_ok(build_reply_json(g_nexus->respond(text)));
    }

    if (req.path == "/v1/learn") {
        const std::string text = nexus::server::json_get_string(req.body, "text");
        if (text.empty()) {
            return json_error(400, "invalid_request", "text vacio");
        }
        g_dirty = true;
        return json_ok(build_learn_json(g_nexus->learn(text)));
    }

    if (req.path == "/v1/reason") {
        const std::string query = nexus::server::json_get_string(req.body, "query");
        if (query.empty()) {
            return json_error(400, "invalid_request", "query vacio");
        }
        return json_ok(build_reply_json(g_nexus->respond(query)));
    }

    if (req.path == "/v1/transfer") {
        const std::string source = nexus::server::json_get_string(req.body, "source");
        const std::string target = nexus::server::json_get_string(req.body, "target");
        if (source.empty() || target.empty()) {
            return json_error(400, "invalid_request", "source y target son obligatorios");
        }
        return json_ok(build_transfer_json(source, target));
    }

    if (req.path == "/v1/synthesize") {
        const std::string intent = nexus::server::json_get_string(req.body, "intent");
        const std::string language = nexus::server::json_get_string(req.body, "language");
        if (intent.empty()) {
            return json_error(400, "invalid_request", "intent vacio");
        }
        return json_ok(build_synthesize_json(intent, language.empty() ? "python" : language));
    }

    if (req.path == "/v1/teach-sense") {
        const std::string word = nexus::server::json_get_string(req.body, "word");
        const std::string sense = nexus::server::json_get_string(req.body, "sense");
        const std::string context = nexus::server::json_get_string(req.body, "context");
        return json_ok(build_teach_sense_json(word, sense, context));
    }

    if (req.path == "/v1/save") {
        persist();
        return json_ok("{\"ok\":true}");
    }

    if (req.path == "/v1/sqlite/save") {
        const std::string path = nexus::server::json_get_string(req.body, "path");
        const std::string target = path.empty() ? "data/nexus.db" : path;
        std::string error;
        if (!g_nexus->save_sqlite(target, &error)) {
            return json_error(500, "sqlite_error", error);
        }
        return json_ok("{\"ok\":true}");
    }

    if (req.path == "/v1/web/learn") {
        std::string urls = nexus::server::json_get_string(req.body, "urls");
        if (urls.empty()) urls = nexus::server::json_get_string(req.body, "url");
        if (urls.empty()) {
            return json_error(400, "invalid_request", "url vacio");
        }
        std::vector<std::string> list;
        {
            std::istringstream ss(urls);
            std::string item;
            while (std::getline(ss, item, ',')) {
                if (!item.empty()) list.push_back(item);
            }
        }
        if (list.empty()) {
            return json_error(400, "invalid_request", "url vacio");
        }
        nexus::storage::SqliteStore store;
        const bool storeOk = store.open("data/nexus.db") && store.ensure_schema();
        nexus::acquisition::WebCycle cycle(*g_nexus, storeOk ? &store : nullptr);
        const auto report = cycle.run(list, 40);
        g_dirty = true;

        std::string out = "{\"ok\":true,";
        out += "\"urlsTried\":" + std::to_string(report.urlsTried) + ",";
        out += "\"urlsFetched\":" + std::to_string(report.urlsFetched) + ",";
        out += "\"documentsSkipped\":" + std::to_string(report.documentsSkipped) + ",";
        out += "\"sentencesConsidered\":" + std::to_string(report.sentencesConsidered) + ",";
        out += "\"factsLearned\":" + std::to_string(report.factsLearned) + ",";
        out += "\"errors\":[";
        for (std::size_t i = 0; i < report.errors.size(); ++i) {
            if (i) out += ",";
            out += "\"" + nexus::server::json_escape(report.errors[i]) + "\"";
        }
        out += "]}";
        return json_ok(out);
    }

    return json_error(404, "not_found", "ruta no encontrada");
}

void on_signal(int) {
    std::cout << "\ncerrando...\n";
    if (g_dirty) persist();
    std::exit(0);
}

}  // namespace

int main(int argc, char** argv) {
    int port = 8765;
    if (argc > 1) {
        try {
            port = std::stoi(argv[1]);
        } catch (...) {
            port = 8765;
        }
    }

    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);

    nexus::Nexus nexus;
    g_nexus = &nexus;

    // Restaurar estado persistido, si existe.
    const std::string saved = read_file(g_statePath);
    if (!saved.empty()) {
        if (nexus.load(saved)) {
            const auto h = nexus.health();
            std::cout << "[state] cargado " << saved.size() << " bytes desde " << g_statePath
                      << " (" << h.concepts << " conceptos, " << h.relations << " relaciones)\n";
        } else {
            std::cerr << "[state] " << g_statePath << " corrupto o incompatible; arrancando limpio\n";
        }
    } else {
        std::cout << "[state] sin estado previo; arrancando limpio\n";
    }

    nexus::server::HttpServer server(port, handle);
    if (!server.start()) {
        std::cerr << "no se pudo abrir el puerto " << port << "\n";
        return 1;
    }

    std::cout << "NEXUS UI -> http://127.0.0.1:" << port << "/\n";
    std::cout << "Ctrl+C para salir (guarda estado).\n";

    while (server.running()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    server.stop();
    if (g_dirty) persist();
    return 0;
}
