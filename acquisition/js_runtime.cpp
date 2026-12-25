#include "acquisition/js_runtime.hpp"

#include "acquisition/js_dom_shim.hpp"
#include "acquisition/web_learner.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>

#if defined(NEXUS_HAVE_QUICKJS)
#include "quickjs.h"
#else
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#endif

namespace nexus::acquisition {

std::string resolve_url(const std::string& base, const std::string& rel) {
    if (rel.empty()) return base;
    const std::string lower = [&] {
        std::string s = rel.substr(0, std::min<std::size_t>(rel.size(), 8));
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    }();
    if (lower.rfind("http://", 0) == 0 || lower.rfind("https://", 0) == 0) return rel;
    if (rel.rfind("//", 0) == 0) {
        const std::size_t schemeEnd = base.find("//");
        if (schemeEnd == std::string::npos) return base;
        return base.substr(0, schemeEnd) + rel;
    }

    // Split the base into scheme://authority and path.
    const std::size_t schemeEnd = base.find("://");
    if (schemeEnd == std::string::npos) return rel;
    const std::size_t authStart = schemeEnd + 3;
    std::size_t pathStart = base.find('/', authStart);
    const std::string origin = pathStart == std::string::npos ? base : base.substr(0, pathStart);
    std::string path = pathStart == std::string::npos ? "/" : base.substr(pathStart);

    const std::size_t cut = path.find_first_of("?#");
    if (cut != std::string::npos) path = path.substr(0, cut);

    if (rel.front() == '/') return origin + rel;

    const std::size_t lastSlash = path.rfind('/');
    std::string dir = lastSlash == std::string::npos ? "/" : path.substr(0, lastSlash + 1);
    return origin + dir + rel;
}

namespace {

/// True when the document has scripts that could change what is rendered.
bool html_needs_js(const std::string& html) {
    if (html.find("<script") == std::string::npos && html.find("<SCRIPT") == std::string::npos)
        return false;
    return true;
}

}  // namespace

#if defined(NEXUS_HAVE_QUICKJS)

namespace {

struct JsHostState {
    std::int64_t deadlineMs{0};
    int timeoutMs{8000};
    std::size_t maxBytes{1024 * 1024};
    std::size_t requests{0};
    std::size_t maxRequests{24};
    bool timedOut{false};
    std::string baseUrl;
};

std::int64_t now_ms() {
    return static_cast<std::int64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

int interrupt_handler(JSContext*, void* opaque) {
    auto* state = static_cast<JsHostState*>(opaque);
    if (!state) return 0;
    if (now_ms() > state->deadlineMs) {
        state->timedOut = true;
        return 1;
    }
    return 0;
}

/// `__nexus_http_request(method, url, body)` -> string | null.
JSValue js_http_request(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* state = static_cast<JsHostState*>(JS_GetContextOpaque(ctx));
    if (!state || argc < 2) return JS_NULL;
    if (state->requests >= state->maxRequests) return JS_NULL;

    const char* method = JS_ToCString(ctx, argv[0]);
    const char* url = JS_ToCString(ctx, argv[1]);
    std::string m = method ? method : "GET";
    std::string u = url ? url : "";
    if (method) JS_FreeCString(ctx, method);
    if (url) JS_FreeCString(ctx, url);
    for (char& c : m) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (u.empty()) return JS_NULL;
    // Only GET is issued from the shim today; a POST from page code returns
    // null so the script sees a failed fetch instead of silent data loss.
    if (m != "GET") return JS_NULL;

    ++state->requests;
    FetchResult r = fetch_url(u, state->timeoutMs, state->maxBytes);
    if (!r.ok) return JS_NULL;
    return JS_NewStringLen(ctx, r.body.data(), static_cast<int>(r.body.size()));
}

/// `__nexus_http_resolve(rel)` -> absolute URL against the page base.
JSValue js_http_resolve(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* state = static_cast<JsHostState*>(JS_GetContextOpaque(ctx));
    if (!state || argc < 1) return JS_NULL;
    const char* rel = JS_ToCString(ctx, argv[0]);
    std::string r = rel ? rel : "";
    if (rel) JS_FreeCString(ctx, rel);
    const std::string resolved = resolve_url(state->baseUrl, r);
    return JS_NewString(ctx, resolved.c_str());
}

JSValue eval_global(JSContext* ctx, const std::string& src, const char* name) {
    return JS_Eval(ctx, src.c_str(), src.size(), name, JS_EVAL_TYPE_GLOBAL);
}

std::string exception_text(JSContext* ctx, JSValue exc) {
    JSValue stack = JS_GetPropertyStr(ctx, exc, "stack");
    if (!JS_IsException(stack) && !JS_IsUndefined(stack) && !JS_IsNull(stack)) {
        const char* s = JS_ToCString(ctx, stack);
        std::string out = s ? s : "";
        if (s) JS_FreeCString(ctx, s);
        JS_FreeValue(ctx, stack);
        if (!out.empty()) return out;
    } else {
        JS_FreeValue(ctx, stack);
    }
    const char* s = JS_ToCString(ctx, exc);
    std::string out = s ? s : "error";
    if (s) JS_FreeCString(ctx, s);
    return out;
}

}  // namespace

JsEngineInfo js_engine_info() { return {true, "quickjs"}; }

JsRenderResult render_page_js(const std::string& html, const std::string& base_url, int timeout_ms,
                              std::size_t max_bytes) {
    JsRenderResult out;
    out.backend = "quickjs";

    if (!html_needs_js(html)) {
        out.ok = true;
        out.html = html;
        return out;
    }

    JSRuntime* rt = JS_NewRuntime();
    if (!rt) {
        out.error = "no se pudo crear el runtime de JavaScript";
        return out;
    }
    // Cap the heap so a pathological page cannot take the process down.
    JS_SetMemoryLimit(rt, 96 * 1024 * 1024);
    JS_SetMaxStackSize(rt, 2 * 1024 * 1024);

    JSContext* ctx = JS_NewContext(rt);
    if (!ctx) {
        JS_FreeRuntime(rt);
        out.error = "no se pudo crear el contexto de JavaScript";
        return out;
    }

    JsHostState state;
    state.timeoutMs = timeout_ms;
    state.maxBytes = max_bytes;
    state.baseUrl = base_url;
    state.deadlineMs = now_ms() + std::max(500, timeout_ms);
    JS_SetContextOpaque(ctx, &state);
    JS_SetInterruptHandler(rt, interrupt_handler, &state);

    JSValue global = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, global, "__nexus_http_request",
                      JS_NewCFunction(ctx, js_http_request, "__nexus_http_request", 3));
    JS_SetPropertyStr(ctx, global, "__nexus_http_resolve",
                      JS_NewCFunction(ctx, js_http_resolve, "__nexus_http_resolve", 1));
    JS_SetPropertyStr(ctx, global, "__nexus_html", JS_NewStringLen(ctx, html.data(),
                                                                  static_cast<int>(html.size())));
    JS_SetPropertyStr(ctx, global, "__nexus_base_url", JS_NewString(ctx, base_url.c_str()));

    auto fail = [&](const std::string& msg) {
        out.ok = false;
        out.error = msg;
        JS_FreeValue(ctx, global);
        JS_FreeContext(ctx);
        JS_FreeRuntime(rt);
        return out;
    };

    JSValue shim = eval_global(ctx, js_dom_shim_source(), "<nexus-dom-shim>");
    if (JS_IsException(shim)) {
        JSValue exc = JS_GetException(ctx);
        const std::string msg = "shim DOM: " + exception_text(ctx, exc);
        JS_FreeValue(ctx, exc);
        return fail(msg);
    }
    JS_FreeValue(ctx, shim);

    JSValue driver = eval_global(ctx, js_dom_driver_source(), "<nexus-dom-driver>");
    if (JS_IsException(driver)) {
        JSValue exc = JS_GetException(ctx);
        const std::string msg = "driver JS: " + exception_text(ctx, exc);
        JS_FreeValue(ctx, exc);
        return fail(msg);
    }
    JS_FreeValue(ctx, driver);

    // Boot: parse the document and execute its scripts.
    JSValue boot = JS_GetPropertyStr(ctx, global, "__nexus_boot");
    if (!JS_IsFunction(ctx, boot)) {
        JS_FreeValue(ctx, boot);
        return fail("driver sin __nexus_boot");
    }
    JSValue htmlVal = JS_GetPropertyStr(ctx, global, "__nexus_html");
    JSValue bootArg[1] = {htmlVal};
    JSValue bootRes = JS_Call(ctx, boot, global, 1, bootArg);
    if (JS_IsException(bootRes)) {
        JSValue exc = JS_GetException(ctx);
        out.error = exception_text(ctx, exc);
        JS_FreeValue(ctx, exc);
    } else if (JS_IsNumber(bootRes)) {
        std::int32_t n = 0;
        JS_ToInt32(ctx, &n, bootRes);
        out.scriptsRun = n < 0 ? 0 : static_cast<std::size_t>(n);
    }
    JS_FreeValue(ctx, bootRes);
    JS_FreeValue(ctx, boot);
    JS_FreeValue(ctx, htmlVal);

    // Drain the microtask + timer queues. Page code that builds content in a
    // promise callback or a timeout only becomes visible after this.
    for (int round = 0; round < 32 && !state.timedOut; ++round) {
        bool progressed = false;
        for (int spin = 0; spin < 4096; ++spin) {
            JSContext* jobCtx = nullptr;
            const int rc = JS_ExecutePendingJob(rt, &jobCtx);
            if (rc <= 0) {
                if (rc < 0) {
                    JSValue exc = JS_GetException(jobCtx ? jobCtx : ctx);
                    const std::string msg = exception_text(ctx, exc);
                    JS_FreeValue(ctx, exc);
                    if (!msg.empty() && out.error.size() < 4000) out.error += " " + msg;
                }
                break;
            }
            progressed = true;
        }
        JSValue flush = JS_GetPropertyStr(ctx, global, "__nexus_flush_timers");
        if (JS_IsFunction(ctx, flush)) {
            JSValue flushed = JS_Call(ctx, flush, global, 0, nullptr);
            if (JS_IsException(flushed)) {
                JSValue exc = JS_GetException(ctx);
                JS_FreeValue(ctx, exc);
            } else if (JS_IsNumber(flushed)) {
                std::int32_t n = 0;
                JS_ToInt32(ctx, &n, flushed);
                if (n > 0) progressed = true;
            }
            JS_FreeValue(ctx, flushed);
        }
        JS_FreeValue(ctx, flush);
        if (!progressed) break;
    }

    // Collect script errors recorded by the driver.
    JSValue errFn = JS_GetPropertyStr(ctx, global, "__nexus_errors");
    if (JS_IsFunction(ctx, errFn)) {
        JSValue errRes = JS_Call(ctx, errFn, global, 0, nullptr);
        if (!JS_IsException(errRes)) {
            const char* s = JS_ToCString(ctx, errRes);
            if (s && *s) {
                if (!out.error.empty()) out.error += "\n";
                out.error += s;
            }
            if (s) JS_FreeCString(ctx, s);
        } else {
            JS_FreeValue(ctx, JS_GetException(ctx));
        }
        JS_FreeValue(ctx, errRes);
    }
    JS_FreeValue(ctx, errFn);

    JSValue ser = JS_GetPropertyStr(ctx, global, "__nexus_serialize");
    if (!JS_IsFunction(ctx, ser)) {
        JS_FreeValue(ctx, ser);
        return fail("driver sin __nexus_serialize");
    }
    JSValue serRes = JS_Call(ctx, ser, global, 0, nullptr);
    if (JS_IsException(serRes)) {
        JSValue exc = JS_GetException(ctx);
        const std::string msg = exception_text(ctx, exc);
        JS_FreeValue(ctx, exc);
        JS_FreeValue(ctx, ser);
        return fail("serialización: " + msg);
    }
    const char* htmlOut = JS_ToCString(ctx, serRes);
    out.html = htmlOut ? htmlOut : "";
    if (htmlOut) JS_FreeCString(ctx, htmlOut);
    JS_FreeValue(ctx, serRes);
    JS_FreeValue(ctx, ser);

    out.ok = !out.html.empty();
    if (state.timedOut) {
        if (!out.error.empty()) out.error += " ";
        out.error += "tiempo de ejecución agotado (" + std::to_string(timeout_ms) + " ms)";
    }
    out.requests = state.requests;

    JS_FreeValue(ctx, global);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    return out;
}

#else  // ------------------------------------------------------- node bridge --

namespace {

std::string shell_quote(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += "\\\"";
        else out += c;
    }
    out += "\"";
    return out;
}

}  // namespace

JsEngineInfo js_engine_info() {
    // Probe for a usable node binary once. Cheap and portable.
    const int rc = std::system("node --version > /dev/null 2>&1");
    if (rc == 0) return {true, "node"};
    return {false, "none"};
}

JsRenderResult render_page_js(const std::string& html, const std::string& base_url, int timeout_ms,
                              std::size_t max_bytes) {
    (void)timeout_ms;
    (void)max_bytes;
    JsRenderResult out;
    out.backend = "node";
    if (!html_needs_js(html)) {
        out.ok = true;
        out.html = html;
        return out;
    }

    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "nexus_js";
    std::error_code ec;
    fs::create_directories(dir, ec);

    const fs::path shimPath = dir / "shim.js";
    const fs::path htmlPath = dir / "page.html";
    const fs::path outPath = dir / "out.html";

    {
        std::ofstream f(shimPath, std::ios::binary);
        if (!f) {
            out.error = "no se pudo escribir el shim JS";
            return out;
        }
        f << "const { execFileSync } = require('child_process');\n";
        f << "global.__nexus_http_request = function (method, url, body) {\n";
        f << "  try {\n";
        f << "    return execFileSync('curl', ['-sSL', '--max-time', '10', url],\n";
        f << "      { maxBuffer: " << (max_bytes > 0 ? max_bytes : 1048576) << " }).toString('utf8');\n";
        f << "  } catch (e) { return null; }\n";
        f << "};\n";
        f << "global.__nexus_http_resolve = function (rel) { try { return new URL(rel, "
          << "'" << base_url << "').href; } catch (e) { return rel; } };\n";
        f << js_dom_shim_source() << "\n";
        f << js_dom_driver_source() << "\n";
        f << "const fs = require('fs');\n";
        f << "const html = fs.readFileSync(process.argv[2], 'utf8');\n";
        f << "try { __nexus_boot(html); } catch (e) {}\n";
        f << "for (let i = 0; i < 32; i++) {\n";
        f << "  try { if (__nexus_flush_timers() === 0) break; } catch (e) { break; }\n";
        f << "}\n";
        f << "fs.writeFileSync(process.argv[3], __nexus_serialize(), 'utf8');\n";
    }
    {
        std::ofstream f(htmlPath, std::ios::binary);
        if (!f) {
            out.error = "no se pudo escribir el HTML temporal";
            return out;
        }
        f << html;
    }

    const std::string cmd = "node " + shell_quote(shimPath.string()) + " " +
                            shell_quote(htmlPath.string()) + " " + shell_quote(outPath.string());
    const int rc = std::system(cmd.c_str());
    if (rc != 0) {
        out.error = "el puente node falló (código " + std::to_string(rc) + ")";
        return out;
    }

    std::ifstream in(outPath, std::ios::binary);
    if (!in) {
        out.error = "node no produjo salida";
        return out;
    }
    std::string rendered((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    out.html = std::move(rendered);
    out.ok = !out.html.empty();
    return out;
}

#endif

}  // namespace nexus::acquisition
