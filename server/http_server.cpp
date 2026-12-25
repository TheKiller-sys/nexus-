#include "server/http_server.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <cstring>
#include <fstream>
#include <sstream>

namespace nexus::server {

namespace {

constexpr int kBacklog = 8;
constexpr std::size_t kMaxRequestBytes = 64u * 1024u * 1024u;  // 64 MB

std::string to_lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string trim(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    const auto e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

/// Parses the request line and headers, returns the header length so the body
/// can be sliced out. Returns 0 on malformed input.
std::size_t parse_head(const std::string& raw, std::string& method, std::string& path,
                       std::string& contentType, std::size_t& contentLength) {
    const auto headEnd = raw.find("\r\n\r\n");
    if (headEnd == std::string::npos) return 0;

    const std::string head = raw.substr(0, headEnd);
    std::istringstream in(head);
    std::string line;

    if (!std::getline(in, line)) return 0;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    {
        std::istringstream rl(line);
        std::string version;
        rl >> method >> path >> version;
        if (method.empty() || path.empty()) return 0;
    }

    contentLength = 0;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        const std::string name = to_lower(trim(line.substr(0, colon)));
        const std::string value = trim(line.substr(colon + 1));
        if (name == "content-length") {
            try {
                contentLength = static_cast<std::size_t>(std::stoull(value));
            } catch (...) {
                contentLength = 0;
            }
        } else if (name == "content-type") {
            contentType = value;
        }
    }
    return headEnd + 4;
}

const char* status_text(int status) {
    switch (status) {
        case 200: return "OK";
        case 400: return "Bad Request";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 413: return "Payload Too Large";
        case 500: return "Internal Server Error";
        default: return "OK";
    }
}

}  // namespace

std::string read_text_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                    out += buf;
                } else {
                    out += c;
                }
        }
    }
    return out;
}

std::string json_get_string(const std::string& json, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    std::size_t pos = json.find(needle);
    if (pos == std::string::npos) return {};
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return {};
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    if (pos >= json.size() || json[pos] != '"') return {};
    ++pos;

    std::string out;
    while (pos < json.size()) {
        const char c = json[pos++];
        if (c == '\\') {
            if (pos >= json.size()) break;
            const char esc = json[pos++];
            switch (esc) {
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'u': {
                    if (pos + 4 > json.size()) return out;
                    unsigned code = 0;
                    for (int i = 0; i < 4; ++i) {
                        const char h = json[pos++];
                        code <<= 4;
                        if (h >= '0' && h <= '9') code |= static_cast<unsigned>(h - '0');
                        else if (h >= 'a' && h <= 'f') code |= static_cast<unsigned>(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') code |= static_cast<unsigned>(h - 'A' + 10);
                    }
                    if (code < 0x80) {
                        out += static_cast<char>(code);
                    } else if (code < 0x800) {
                        out += static_cast<char>(0xC0 | (code >> 6));
                        out += static_cast<char>(0x80 | (code & 0x3F));
                    } else {
                        out += static_cast<char>(0xE0 | (code >> 12));
                        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                        out += static_cast<char>(0x80 | (code & 0x3F));
                    }
                    break;
                }
                default: out += esc; break;
            }
        } else if (c == '"') {
            break;
        } else {
            out += c;
        }
    }
    return out;
}

HttpServer::HttpServer(int port, Handler handler) : port_(port), handler_(std::move(handler)) {}

HttpServer::~HttpServer() { stop(); }

bool HttpServer::start() {
    if (running_.load()) return true;

    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    const SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        WSACleanup();
        return false;
    }

    int reuse = 1;
    ::setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse),
                 sizeof(reuse));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(static_cast<unsigned short>(port_));

    if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        ::closesocket(s);
        WSACleanup();
        return false;
    }
    if (::listen(s, kBacklog) == SOCKET_ERROR) {
        ::closesocket(s);
        WSACleanup();
        return false;
    }

    listenSocket_ = static_cast<unsigned long long>(s);
    running_.store(true);
    thread_ = std::thread([this] { loop(); });
    return true;
}

void HttpServer::stop() {
    if (!running_.exchange(false)) {
        if (thread_.joinable()) thread_.join();
        return;
    }
    if (listenSocket_ != ~0ull) {
        ::closesocket(static_cast<SOCKET>(listenSocket_));
        listenSocket_ = ~0ull;
    }
    if (thread_.joinable()) thread_.join();
    WSACleanup();
}

void HttpServer::loop() {
    while (running_.load()) {
        const SOCKET client = ::accept(static_cast<SOCKET>(listenSocket_), nullptr, nullptr);
        if (client == INVALID_SOCKET) {
            if (!running_.load()) break;
            continue;
        }
        handle_client(static_cast<unsigned long long>(client));
        ::closesocket(client);
    }
}

void HttpServer::handle_client(unsigned long long clientSocket) {
    const SOCKET client = static_cast<SOCKET>(clientSocket);

    std::string raw;
    raw.reserve(8192);
    char buf[8192];

    std::string method, path, contentType;
    std::size_t contentLength = 0;
    std::size_t headLen = 0;

    // Read until headers are complete.
    while (true) {
        const int n = ::recv(client, buf, sizeof(buf), 0);
        if (n <= 0) return;
        raw.append(buf, static_cast<std::size_t>(n));
        headLen = parse_head(raw, method, path, contentType, contentLength);
        if (headLen != 0) break;
        if (raw.size() > 65536) {
            Response bad;
            bad.status = 400;
            bad.body = R"({"error":"header too large"})";
            const std::string out = "HTTP/1.1 400 Bad Request\r\nContent-Type: application/json\r\n"
                                    "Content-Length: " + std::to_string(bad.body.size()) +
                                    "\r\nConnection: close\r\n\r\n" + bad.body;
            ::send(client, out.data(), static_cast<int>(out.size()), 0);
            return;
        }
    }

    if (contentLength > kMaxRequestBytes) {
        const std::string body = R"({"error":"payload too large"})";
        const std::string out = "HTTP/1.1 413 Payload Too Large\r\nContent-Type: application/json\r\n"
                                "Content-Length: " + std::to_string(body.size()) +
                                "\r\nConnection: close\r\n\r\n" + body;
        ::send(client, out.data(), static_cast<int>(out.size()), 0);
        return;
    }

    // Read remaining body.
    while (raw.size() < headLen + contentLength) {
        const int n = ::recv(client, buf, sizeof(buf), 0);
        if (n <= 0) break;
        raw.append(buf, static_cast<std::size_t>(n));
    }

    Request req;
    req.method = method;
    req.path = path;
    req.contentType = contentType;
    if (raw.size() > headLen) {
        req.body = raw.substr(headLen, contentLength == 0 ? std::string::npos : contentLength);
    }

    Response res;
    try {
        res = handler_(req);
    } catch (const std::exception& e) {
        res.status = 500;
        res.contentType = "application/json";
        res.body = std::string("{\"error\":\"") + json_escape(e.what()) + "\"}";
    } catch (...) {
        res.status = 500;
        res.contentType = "application/json";
        res.body = R"({"error":"internal error"})";
    }

    std::ostringstream out;
    out << "HTTP/1.1 " << res.status << ' ' << status_text(res.status) << "\r\n";
    out << "Content-Type: " << res.contentType << "\r\n";
    out << "Content-Length: " << res.body.size() << "\r\n";
    out << "Access-Control-Allow-Origin: *\r\n";
    out << "Access-Control-Allow-Headers: Content-Type\r\n";
    out << "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n";
    out << "Connection: close\r\n\r\n";
    out << res.body;

    const std::string payload = out.str();
    std::size_t sent = 0;
    while (sent < payload.size()) {
        const int n = ::send(client, payload.data() + sent,
                             static_cast<int>(payload.size() - sent), 0);
        if (n <= 0) break;
        sent += static_cast<std::size_t>(n);
    }
}

}  // namespace nexus::server
