#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <thread>

namespace nexus::server {

/// Minimal single-threaded HTTP/1.1 server built on raw sockets.
/// No external dependencies. Handles one request at a time, which is enough
/// for a local single-user UI.
class HttpServer {
public:
    struct Request {
        std::string method;
        std::string path;
        std::string body;
        std::string contentType;
    };
    struct Response {
        int status{200};
        std::string contentType{"application/json"};
        std::string body;
    };

    using Handler = std::function<Response(const Request&)>;

    HttpServer(int port, Handler handler);
    ~HttpServer();

    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;

    /// Binds and starts accepting connections on a background thread.
    bool start();

    /// Signals the accept loop to stop and joins the thread.
    void stop();

    [[nodiscard]] bool running() const noexcept { return running_.load(); }
    [[nodiscard]] int port() const noexcept { return port_; }

private:
    void loop();
    void handle_client(unsigned long long clientSocket);

    int port_;
    Handler handler_;
    std::atomic<bool> running_{false};
    std::thread thread_;
    unsigned long long listenSocket_{~0ull};
};

/// Reads a file from disk into a string. Returns empty on failure.
std::string read_text_file(const std::string& path);

/// Minimal JSON string escaping for embedding text in responses.
std::string json_escape(const std::string& s);

/// Extracts a top-level string field from a flat JSON object. Returns empty
/// when the key is absent. Not a general JSON parser: only supports flat
/// objects with string values, which is all the chat endpoint needs.
std::string json_get_string(const std::string& json, const std::string& key);

}  // namespace nexus::server
