#include "acquisition/web_learner.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#endif

namespace nexus::acquisition {
namespace {

std::string to_lower_copy(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

}  // namespace

std::string content_hash(const std::string& text) {
    std::uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : text) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(h));
    return std::string(buf);
}

std::string html_to_text(const std::string& html) {
    const std::string lowered = to_lower_copy(html);
    std::string out;
    out.reserve(html.size());

    std::size_t i = 0;
    const std::size_t n = html.size();
    while (i < n) {
        const char c = html[i];

        if (c == '<') {
            // Comment block: skip to `-->`.
            if (i + 4 <= n && lowered.compare(i, 4, "<!--") == 0) {
                const std::size_t end = lowered.find("-->", i + 4);
                if (end == std::string::npos) break;
                i = end + 3;
                continue;
            }
            // Non-content blocks: skip from the open tag to its matching close.
            static const char* kSkip[] = {"script", "style", "noscript"};
            bool consumed = false;
            for (const char* tag : kSkip) {
                const std::string open = std::string("<") + tag;
                if (lowered.compare(i, open.size(), open) == 0 &&
                    (i + open.size() >= n || !std::isalpha(static_cast<unsigned char>(lowered[i + open.size()])))) {
                    const std::string close = std::string("</") + tag;
                    const std::size_t end = lowered.find(close, i + open.size());
                    if (end == std::string::npos) {
                        i = n;  // unclosed block: nothing else is content
                    } else {
                        const std::size_t gt = html.find('>', end);
                        i = (gt == std::string::npos) ? n : gt + 1;
                    }
                    consumed = true;
                    break;
                }
            }
            if (consumed) continue;

            // Any other tag: skip it and emit a separating space.
            const std::size_t end = html.find('>', i);
            if (end == std::string::npos) break;
            i = end + 1;
            if (!out.empty() && out.back() != ' ') out.push_back(' ');
            continue;
        }

        out.push_back(c);
        ++i;
    }

    // Decode the handful of entities that actually show up in prose.
    struct Entity { const char* from; const char* to; };
    static const Entity kEntities[] = {
        {"&nbsp;", " "}, {"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"},
        {"&quot;", "\""}, {"&#39;", "'"}, {"&aacute;", "á"}, {"&eacute;", "é"},
        {"&iacute;", "í"}, {"&oacute;", "ó"}, {"&uacute;", "ú"}, {"&ntilde;", "ñ"},
    };
    for (const auto& e : kEntities) {
        const std::size_t f = e.from ? std::strlen(e.from) : 0;
        std::size_t pos = 0;
        while (f && (pos = out.find(e.from, pos)) != std::string::npos) {
            out.replace(pos, f, e.to);
            pos += std::strlen(e.to);
        }
    }

    // Collapse runs of whitespace.
    std::string clean;
    clean.reserve(out.size());
    bool lastSpace = true;
    for (char c : out) {
        const bool ws = std::isspace(static_cast<unsigned char>(c)) != 0;
        if (ws) {
            if (!lastSpace) clean.push_back(' ');
            lastSpace = true;
        } else {
            clean.push_back(c);
            lastSpace = false;
        }
    }
    while (!clean.empty() && clean.back() == ' ') clean.pop_back();
    return clean;
}

namespace {

/// True when a candidate looks like something the semantic engine can chew on:
/// carries letters, has a verb-ish length, and is not obviously markup/code.
bool plausible_sentence(const std::string& s) {
    if (s.size() < 16 || s.size() > 320) return false;
    std::size_t letters = 0;
    for (unsigned char c : s) {
        if (std::isalpha(c) || c >= 0xC0) ++letters;
    }
    if (letters < s.size() * 0.55) return false;
    // Code/markup smells.
    if (s.find("{{") != std::string::npos || s.find("}}") != std::string::npos) return false;
    if (s.find("http://") != std::string::npos || s.find("https://") != std::string::npos) return false;
    if (s.find(';') != std::string::npos && s.find('=') != std::string::npos) return false;
    // Needs at least two words.
    std::size_t words = 0;
    bool inWord = false;
    for (char c : s) {
        if (std::isspace(static_cast<unsigned char>(c))) {
            inWord = false;
        } else if (!inWord) {
            inWord = true;
            ++words;
        }
    }
    return words >= 4;
}

}  // namespace

std::vector<std::string> extract_sentences(const std::string& text, std::size_t maxSentences) {
    std::vector<std::string> out;
    std::string cur;
    auto flush = [&]() {
        // Trim.
        std::size_t b = 0, e = cur.size();
        while (b < e && std::isspace(static_cast<unsigned char>(cur[b]))) ++b;
        while (e > b && std::isspace(static_cast<unsigned char>(cur[e - 1]))) --e;
        std::string s = cur.substr(b, e - b);
        cur.clear();
        if (plausible_sentence(s)) out.push_back(std::move(s));
    };
    for (std::size_t i = 0; i < text.size() && out.size() < maxSentences; ++i) {
        const char c = text[i];
        cur.push_back(c);
        const bool boundary = (c == '.' || c == '!' || c == '?');
        if (boundary) {
            // Only split when followed by whitespace/end, so decimals and
            // abbreviations inside a word do not break the sentence.
            if (i + 1 >= text.size() || std::isspace(static_cast<unsigned char>(text[i + 1]))) {
                flush();
            }
        }
    }
    flush();
    return out;
}

std::string AcquisitionReport::summary() const {
    std::string s = "urls " + std::to_string(urlsTried) + ", fetched " +
                    std::to_string(urlsFetched) + ", skipped " +
                    std::to_string(documentsSkipped) + ", frases " +
                    std::to_string(sentencesConsidered) + ", aprendidas " +
                    std::to_string(factsLearned);
    if (!errors.empty()) s += " (" + std::to_string(errors.size()) + " errores)";
    return s;
}

#ifdef _WIN32
namespace {

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0,
                                      nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), n, nullptr,
                        nullptr);
    return s;
}

}  // namespace

FetchResult fetch_url(const std::string& url, int timeoutMs, std::size_t maxBytes) {
    FetchResult result;

    const std::wstring wurl = widen(url);
    URL_COMPONENTS uc;
    std::memset(&uc, 0, sizeof(uc));
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {0};
    wchar_t path[2048] = {0};
    uc.lpszHostName = host;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(host));
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(path));

    if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) {
        result.error = "URL inválida";
        return result;
    }
    const bool secure = (uc.nScheme == INTERNET_SCHEME_HTTPS);

    HINTERNET session = WinHttpOpen(L"nexus-acquisition/1.0",
                                    WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        // Fall back to a direct connection: some hosts have no proxy config.
        session = WinHttpOpen(L"nexus-acquisition/1.0", WINHTTP_ACCESS_TYPE_NO_PROXY,
                              WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!session) {
        result.error = "no se pudo abrir la sesión HTTP";
        return result;
    }
    WinHttpSetTimeouts(session, timeoutMs, timeoutMs, timeoutMs, timeoutMs);

    HINTERNET connect = WinHttpConnect(session, host, uc.nPort, 0);
    if (!connect) {
        result.error = "no se pudo conectar con el host";
        WinHttpCloseHandle(session);
        return result;
    }

    DWORD flags = secure ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET request = WinHttpOpenRequest(connect, L"GET", path, nullptr,
                                           WINHTTP_NO_REFERER,
                                           WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!request) {
        result.error = "no se pudo crear la petición";
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return result;
    }

    // Follow redirects (up to 5) and accept any content type we can parse.
    DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect));

    if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request, nullptr)) {
        result.error = "falló la petición HTTP";
        WinHttpCloseHandle(request);
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return result;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                        WINHTTP_NO_HEADER_INDEX);
    result.status = static_cast<int>(status);

    // Capture Content-Type so callers can pick a parser (HTML, PDF, plain).
    {
        wchar_t ctBuf[256] = {0};
        DWORD ctSize = sizeof(ctBuf);
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_TYPE, WINHTTP_HEADER_NAME_BY_INDEX,
                                ctBuf, &ctSize, WINHTTP_NO_HEADER_INDEX)) {
            result.contentType = narrow(ctBuf);
        }
    }
    // Final URL after redirects: relative links must resolve against it.
    {
        wchar_t urlBuf[2048] = {0};
        DWORD urlSize = sizeof(urlBuf);
        if (WinHttpQueryOption(request, WINHTTP_OPTION_URL, urlBuf, &urlSize)) {
            result.finalUrl = narrow(urlBuf);
        }
    }
    if (result.finalUrl.empty()) result.finalUrl = url;

    const DWORD kBuffer = 8192;
    std::string body;
    DWORD available = 0;
    do {
        available = 0;
        if (!WinHttpQueryDataAvailable(request, &available)) break;
        if (available == 0) break;
        const DWORD toRead = std::min<DWORD>(available, kBuffer);
        std::string chunk(toRead, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(request, chunk.data(), toRead, &read) || read == 0) break;
        body.append(chunk.data(), read);
        if (body.size() >= maxBytes) break;
    } while (available > 0);

    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);

    result.ok = result.status >= 200 && result.status < 300 && !body.empty();
    if (!result.ok && result.error.empty()) {
        result.error = "HTTP " + std::to_string(result.status);
    }
    result.body = std::move(body);
    return result;
}

#else  // ---------------------------------------------------------- POSIX -----

#include "acquisition/js_runtime.hpp"

#include <cstdlib>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

#ifdef NEXUS_HAVE_OPENSSL
#include <openssl/err.h>
#include <openssl/ssl.h>
#endif

namespace {

struct ParsedUrl {
    bool ok{false};
    bool tls{false};
    std::string host;
    std::string port;
    std::string path;
};

ParsedUrl parse_url(const std::string& url) {
    ParsedUrl p;
    std::size_t schemeEnd = url.find("://");
    if (schemeEnd == std::string::npos) return p;
    const std::string scheme = url.substr(0, schemeEnd);
    p.tls = scheme == "https";
    if (scheme != "http" && !p.tls) return p;

    const std::size_t authStart = schemeEnd + 3;
    const std::size_t slash = url.find('/', authStart);
    const std::string authority = url.substr(authStart, slash == std::string::npos
                                                           ? std::string::npos
                                                           : slash - authStart);
    p.path = slash == std::string::npos ? "/" : url.substr(slash);
    if (p.path.empty()) p.path = "/";

    const std::size_t colon = authority.rfind(':');
    if (colon != std::string::npos && authority.find(']') == std::string::npos) {
        p.host = authority.substr(0, colon);
        p.port = authority.substr(colon + 1);
    } else {
        p.host = authority;
        p.port = p.tls ? "443" : "80";
    }
    p.ok = !p.host.empty();
    return p;
}

struct Conn {
    int fd{-1};
#ifdef NEXUS_HAVE_OPENSSL
    SSL_CTX* ctx{nullptr};
    SSL* ssl{nullptr};
#endif

    void close_all() {
#ifdef NEXUS_HAVE_OPENSSL
        if (ssl) { SSL_free(ssl); ssl = nullptr; }
        if (ctx) { SSL_CTX_free(ctx); ctx = nullptr; }
#endif
        if (fd >= 0) { ::close(fd); fd = -1; }
    }

    bool write_all(const std::string& data) {
        std::size_t sent = 0;
        while (sent < data.size()) {
#ifdef NEXUS_HAVE_OPENSSL
            if (ssl) {
                const int n = SSL_write(ssl, data.data() + sent, static_cast<int>(data.size() - sent));
                if (n <= 0) return false;
                sent += static_cast<std::size_t>(n);
                continue;
            }
#endif
            const ssize_t n = ::send(fd, data.data() + sent, data.size() - sent, 0);
            if (n <= 0) return false;
            sent += static_cast<std::size_t>(n);
        }
        return true;
    }

    int read_some(char* buf, std::size_t cap) {
#ifdef NEXUS_HAVE_OPENSSL
        if (ssl) {
            const int n = SSL_read(ssl, buf, static_cast<int>(cap));
            return n;
        }
#endif
        return static_cast<int>(::recv(fd, buf, cap, 0));
    }
};

bool tcp_connect(Conn& conn, const std::string& host, const std::string& port, int timeoutMs) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(host.c_str(), port.c_str(), &hints, &res) != 0) return false;

    int fd = -1;
    for (addrinfo* p = res; p; p = p->ai_next) {
        fd = ::socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd < 0) continue;
        timeval tv{};
        tv.tv_sec = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        if (::connect(fd, p->ai_addr, p->ai_addrlen) == 0) break;
        ::close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0) return false;
    conn.fd = fd;
    return true;
}

bool start_tls(Conn& conn, const std::string& host) {
#ifdef NEXUS_HAVE_OPENSSL
    static bool initialized = false;
    if (!initialized) {
        SSL_library_init();
        SSL_load_error_strings();
        initialized = true;
    }
    conn.ctx = SSL_CTX_new(TLS_client_method());
    if (!conn.ctx) return false;
    SSL_CTX_set_default_verify_paths(conn.ctx);
    SSL_CTX_set_verify(conn.ctx, SSL_VERIFY_PEER, nullptr);
    conn.ssl = SSL_new(conn.ctx);
    if (!conn.ssl) return false;
    SSL_set_tlsext_host_name(conn.ssl, host.c_str());
    SSL_set_fd(conn.ssl, conn.fd);
    return SSL_connect(conn.ssl) == 1;
#else
    (void)conn;
    (void)host;
    return false;
#endif
}

std::string lower_copy(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

struct HttpResponse {
    int status{0};
    std::string contentType;
    std::string location;
    std::string body;
    bool ok{false};
    std::string error;
};

/// Reads a full response (headers + body) honouring Content-Length and chunked.
HttpResponse read_response(Conn& conn, std::size_t maxBytes) {
    HttpResponse r;
    std::string raw;
    char buf[16384];
    std::size_t headerEnd = std::string::npos;

    // The request sends "Connection: close", so reading until EOF is correct
    // and needs no Content-Length guesswork. The hard cap keeps a hostile or
    // endless response from eating memory.
    const std::size_t hardCap = maxBytes + 128 * 1024;
    while (raw.size() < hardCap) {
        const int n = conn.read_some(buf, sizeof(buf));
        if (n <= 0) break;
        raw.append(buf, static_cast<std::size_t>(n));
        if (headerEnd == std::string::npos) {
            headerEnd = raw.find("\r\n\r\n");
            if (headerEnd == std::string::npos && raw.size() > 64 * 1024) {
                r.error = "cabeceras demasiado grandes";
                return r;
            }
        }
    }

    if (headerEnd == std::string::npos) {
        r.error = "respuesta HTTP incompleta";
        return r;
    }
    const std::string headers = raw.substr(0, headerEnd);
    const std::string body = raw.substr(headerEnd + 4);

    // Status line: HTTP/1.1 200 OK
    const std::size_t sp1 = headers.find(' ');
    if (sp1 != std::string::npos) r.status = std::atoi(headers.c_str() + sp1 + 1);

    std::string lowered = lower_copy(headers);
    auto header_value = [&](const char* name) -> std::string {
        const std::string key = std::string(name) + ":";
        const std::size_t pos = lowered.find(key);
        if (pos == std::string::npos) return {};
        std::size_t start = pos + key.size();
        while (start < headers.size() && (headers[start] == ' ' || headers[start] == '\t')) ++start;
        std::size_t end = headers.find("\r\n", start);
        if (end == std::string::npos) end = headers.size();
        return headers.substr(start, end - start);
    };
    r.contentType = header_value("content-type");
    r.location = header_value("location");

    const std::string te = lower_copy(header_value("transfer-encoding"));
    if (te.find("chunked") != std::string::npos) {
        std::string decoded;
        std::size_t pos = 0;
        while (pos < body.size()) {
            const std::size_t lineEnd = body.find("\r\n", pos);
            if (lineEnd == std::string::npos) break;
            const std::string sizeLine = body.substr(pos, lineEnd - pos);
            const std::size_t chunkSize = static_cast<std::size_t>(std::strtoul(sizeLine.c_str(), nullptr, 16));
            pos = lineEnd + 2;
            if (chunkSize == 0) break;
            if (pos + chunkSize > body.size()) break;
            decoded.append(body, pos, chunkSize);
            pos += chunkSize + 2;
            if (decoded.size() >= maxBytes) break;
        }
        r.body = std::move(decoded);
    } else {
        r.body = body;
    }
    if (r.body.size() > maxBytes) r.body.resize(maxBytes);
    r.ok = true;
    return r;
}

}  // namespace

FetchResult fetch_url(const std::string& url, int timeoutMs, std::size_t maxBytes) {
    FetchResult result;
    std::string current = url;

    for (int hop = 0; hop < 6; ++hop) {
        const ParsedUrl parsed = parse_url(current);
        if (!parsed.ok) {
            result.error = "URL inválida";
            return result;
        }
        Conn conn;
        if (!tcp_connect(conn, parsed.host, parsed.port, timeoutMs)) {
            result.error = "no se pudo conectar con el host";
            return result;
        }
        if (parsed.tls && !start_tls(conn, parsed.host)) {
            conn.close_all();
            result.error = "TLS no disponible (compilar con OpenSSL: NEXUS_WITH_OPENSSL)";
            return result;
        }

        const std::string request = "GET " + parsed.path + " HTTP/1.1\r\n" +
                                    "Host: " + parsed.host + "\r\n" +
                                    "User-Agent: nexus-acquisition/1.0\r\n" +
                                    "Accept: text/html,application/pdf,text/plain,*/*\r\n" +
                                    "Accept-Encoding: identity\r\n" +
                                    "Connection: close\r\n\r\n";
        if (!conn.write_all(request)) {
            conn.close_all();
            result.error = "falló el envío de la petición";
            return result;
        }
        HttpResponse response = read_response(conn, maxBytes);
        conn.close_all();
        if (!response.ok) {
            result.error = response.error;
            return result;
        }

        result.status = response.status;
        result.contentType = response.contentType;
        result.finalUrl = current;

        if ((response.status == 301 || response.status == 302 || response.status == 303 ||
             response.status == 307 || response.status == 308) &&
            !response.location.empty() && hop < 5) {
            current = resolve_url(current, response.location);
            continue;
        }

        result.body = std::move(response.body);
        result.ok = response.status >= 200 && response.status < 300 && !result.body.empty();
        if (!result.ok && result.error.empty()) result.error = "HTTP " + std::to_string(result.status);
        return result;
    }
    result.error = "demasiadas redirecciones";
    return result;
}

#endif

}  // namespace nexus::acquisition
