#pragma once

namespace nexus::acquisition {

/// Bootstrap JavaScript that installs a minimal DOM on the global object.
///
/// The shim is pure ECMAScript (no host APIs beyond one function injected by
/// the runtime, `__nexus_http_get`), so the same source runs on QuickJS and on
/// the external `node` bridge. It is intentionally small: it implements the
/// surface a page script needs in order to produce visible text — a parser for
/// the initial document, node/element creation, innerHTML/textContent,
/// querySelector(All), a synchronous fetch shim and a timer queue — and nothing
/// else (no layout, no CSS engine, no canvas).
[[nodiscard]] const char* js_dom_shim_source();

/// Installs the driver on top of the shim: parses `__nexus_html`, runs the
/// page scripts in order, drains the microtask/timer queues and returns the
/// serialized document. Needs `__nexus_next_script()` and `__nexus_script_count()`
/// from the host.
[[nodiscard]] const char* js_dom_driver_source();

}  // namespace nexus::acquisition
