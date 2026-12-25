#pragma once

#include <cstddef>
#include <string>

namespace nexus::acquisition {

/// Which JavaScript engine backs `render_page_js`.
struct JsEngineInfo {
    bool available{false};
    /// "quickjs" (embedded), "node" (external process) or "none".
    std::string backend{"none"};
};

struct JsRenderResult {
    bool ok{false};
    /// Serialized document after the page scripts ran.
    std::string html;
    /// Errors raised by page scripts (collected, never thrown at the caller).
    std::string error;
    std::size_t scriptsRun{0};
    std::size_t requests{0};
    std::string backend{"none"};
};

/// Which engine is actually available in this build/runtime.
[[nodiscard]] JsEngineInfo js_engine_info();

/// Parses `html`, executes its scripts (inline and same-origin `src`), drains
/// the microtask + timer queues and returns the resulting serialized document.
///
/// The DOM is a deliberately small shim (no layout, no CSS, no canvas): enough
/// for scripts that build content with innerHTML/appendChild/fetch to produce
/// visible text. Script failures never abort the render — they are reported in
/// `error` and whatever the page built is still returned.
[[nodiscard]] JsRenderResult render_page_js(const std::string& html,
                                            const std::string& base_url,
                                            int timeout_ms = 8000,
                                            std::size_t max_bytes = 1024 * 1024);

/// Resolves `rel` against `base`. Handles absolute URLs, protocol-relative,
/// root-relative and path-relative forms. Returns `rel` unchanged when it
/// cannot be resolved.
[[nodiscard]] std::string resolve_url(const std::string& base, const std::string& rel);

}  // namespace nexus::acquisition
