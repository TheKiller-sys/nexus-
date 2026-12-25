#include "server/http_server.hpp"

#include "core/nexus.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <string>

#include "test_harness.hpp"

namespace {

/// Sends a raw HTTP request to 127.0.0.1:port and returns the full response
/// (headers + body). Returns empty string on connection failure.
std::string http_request(int port, const std::string& request) {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return {};

    const SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        WSACleanup();
        return {};
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<unsigned short>(port));
    ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        ::closesocket(s);
        WSACleanup();
        return {};
    }

    ::send(s, request.data(), static_cast<int>(request.size()), 0);

    std::string response;
    char buf[4096];
    while (true) {
        const int n = ::recv(s, buf, sizeof(buf), 0);
        if (n <= 0) break;
        response.append(buf, static_cast<std::size_t>(n));
    }

    ::closesocket(s);
    WSACleanup();
    return response;
}

std::string body_of(const std::string& response) {
    const auto pos = response.find("\r\n\r\n");
    if (pos == std::string::npos) return {};
    return response.substr(pos + 4);
}

}  // namespace

NEXUS_TEST(http_server_health_endpoint) {
    nexus::server::HttpServer server(18765, [](const auto&) {
        nexus::server::HttpServer::Response r;
        r.body = R"({"status":"ok"})";
        return r;
    });
    CHECK(server.start());

    const auto resp = http_request(18765, "GET /health HTTP/1.1\r\nHost: x\r\n\r\n");
    CHECK_MSG(resp.find("200 OK") != std::string::npos, "respuesta: " + resp);
    CHECK(body_of(resp).find("ok") != std::string::npos);

    server.stop();
}

NEXUS_TEST(http_server_receives_post_body) {
    std::string captured;
    nexus::server::HttpServer server(18766, [&captured](const auto& req) {
        captured = req.body;
        nexus::server::HttpServer::Response r;
        r.body = R"({"ok":true})";
        return r;
    });
    CHECK(server.start());

    const std::string payload = R"({"text":"hola mundo"})";
    const std::string req = "POST /chat HTTP/1.1\r\nHost: x\r\nContent-Type: application/json\r\n"
                            "Content-Length: " + std::to_string(payload.size()) + "\r\n\r\n" + payload;
    const auto resp = http_request(18766, req);
    CHECK_MSG(resp.find("200 OK") != std::string::npos, "respuesta: " + resp);
    CHECK_EQ(captured, payload);

    server.stop();
}

NEXUS_TEST(http_server_handles_large_body) {
    // 2 MB of text: the UI promises no character limit.
    const std::string big(2u * 1024u * 1024u, 'a');
    std::size_t capturedSize = 0;
    nexus::server::HttpServer server(18767, [&capturedSize](const auto& req) {
        capturedSize = req.body.size();
        nexus::server::HttpServer::Response r;
        r.body = R"({"ok":true})";
        return r;
    });
    CHECK(server.start());

    const std::string payload = R"({"text":")" + big + R"("})";
    const std::string req = "POST /chat HTTP/1.1\r\nHost: x\r\nContent-Type: application/json\r\n"
                            "Content-Length: " + std::to_string(payload.size()) + "\r\n\r\n" + payload;
    const auto resp = http_request(18767, req);
    CHECK_MSG(resp.find("200 OK") != std::string::npos, "respuesta: " + resp);
    CHECK_EQ(capturedSize, payload.size());

    server.stop();
}

NEXUS_TEST(json_get_string_roundtrip) {
    const std::string json = R"({"text":"hola \"mundo\"\nlinea","mode":"learn"})";
    CHECK_EQ(nexus::server::json_get_string(json, "text"), std::string("hola \"mundo\"\nlinea"));
    CHECK_EQ(nexus::server::json_get_string(json, "mode"), std::string("learn"));
    CHECK(nexus::server::json_get_string(json, "missing").empty());
}

// ---------------------------------------------------------------------------
// Persistencia del servidor: save() -> disco -> load() en instancia nueva.
// Es exactamente el ciclo que hace server_main al arrancar y al cerrar.
// ---------------------------------------------------------------------------
NEXUS_TEST(server_persistence_round_trip_preserves_learned_fact) {
    nexus::Nexus first;
    first.learn("un perro es un animal");
    const auto before = first.health();
    CHECK(before.concepts > 0);

    // save() -> bytes -> load() en una instancia distinta.
    const std::string blob = first.save();
    CHECK_MSG(!blob.empty(), "save() devolvio vacio");

    nexus::Nexus second;
    CHECK_MSG(second.load(blob), "load() rechazo el blob guardado");

    const auto after = second.health();
    CHECK_MSG(after.concepts >= before.concepts,
              "conceptos perdidos: antes=" + std::to_string(before.concepts) +
                  " despues=" + std::to_string(after.concepts));

    // Lo aprendido sigue consultable tras recargar.
    const auto r = second.respond("que es un perro");
    CHECK_MSG(r.text.find("animal") != std::string::npos,
              "tras recargar no recupera el conocimiento: " + r.text);
}

NEXUS_TEST(server_persistence_dirty_flag_tracks_learning) {
    // El servidor marca dirty al aprender y guarda al cerrar. Verificamos que
    // aprender cambia el estado serializado, que es la condicion para guardar.
    nexus::Nexus a;
    const std::string empty = a.save();
    a.learn("un gato es un animal");
    const std::string learned = a.save();

    CHECK_MSG(learned.size() != empty.size(),
              "save() no cambio tras aprender (tamano identico: " +
                  std::to_string(empty.size()) + ")");
    CHECK_MSG(learned.size() > empty.size(), "save() deberia crecer al aprender");
}
