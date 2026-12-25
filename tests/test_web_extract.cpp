#include "test_harness.hpp"

#include "acquisition/inflate.hpp"
#include "acquisition/js_runtime.hpp"
#include "acquisition/pdf_text.hpp"

#include <fstream>
#include <string>

using namespace nexus::acquisition;

namespace {

std::string read_fixture(const std::string& name) {
    const std::string path = std::string(NEXUS_SOURCE_DIR) + "/tests/fixtures/" + name;
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

}  // namespace

// --------------------------------------------------------------- inflate ----

NEXUS_TEST(zlib_inflate_roundtrip) {
    const std::string compressed = read_fixture("zlib_sample.bin");
    const std::string expected = read_fixture("zlib_sample.txt");
    CHECK(!compressed.empty());
    CHECK(!expected.empty());

    std::string out;
    const bool ok = zlib_inflate(compressed, out);
    CHECK_MSG(ok, "zlib_inflate devolvió false");
    CHECK_EQ(out.size(), expected.size());
    CHECK(out == expected);
}

NEXUS_TEST(zlib_inflate_rejects_corrupt_stream) {
    std::string bad = "not a zlib stream at all";
    std::string out;
    CHECK(!zlib_inflate(bad, out));
}

// -------------------------------------------------------------------- PDF ----

NEXUS_TEST(pdf_extracts_plain_text) {
    const std::string pdf = read_fixture("simple.pdf");
    CHECK(!pdf.empty());
    CHECK(looks_like_pdf(pdf));
    const PdfExtractResult r = extract_pdf_text(pdf);
    CHECK_MSG(r.ok, r.error);
    CHECK(r.text.find("Hola mundo desde Nexus") != std::string::npos);
}

NEXUS_TEST(pdf_extracts_flate_text) {
    const std::string pdf = read_fixture("flate.pdf");
    CHECK(!pdf.empty());
    const PdfExtractResult r = extract_pdf_text(pdf);
    CHECK_MSG(r.ok, r.error);
    CHECK(r.text.find("Primera linea") != std::string::npos);
    CHECK(r.text.find("Segunda linea") != std::string::npos);
    CHECK(r.streamsDecoded >= 1);
}

NEXUS_TEST(pdf_extracts_via_tounicode_cmap) {
    const std::string pdf = read_fixture("cmap.pdf");
    CHECK(!pdf.empty());
    const PdfExtractResult r = extract_pdf_text(pdf);
    CHECK_MSG(r.ok, r.error);
    // Codes: 0001=N, 0002=X, 0003..0005=a..c -> "NXabc"
    CHECK_MSG(r.text.find("NXabc") != std::string::npos, r.text);
}

NEXUS_TEST(pdf_rejects_non_pdf) {
    const PdfExtractResult r = extract_pdf_text("<html>no es un pdf</html>");
    CHECK(!r.ok);
    CHECK(!r.error.empty());
}

// --------------------------------------------------------------------- JS ----

NEXUS_TEST(js_runs_inline_script_and_builds_dom) {
    const auto info = js_engine_info();
    CHECK_MSG(info.available, "ningún motor JS disponible");
    CHECK(info.backend == "quickjs" || info.backend == "node");

    const std::string html =
        "<html><body><div id=\"out\"></div>"
        "<script>document.getElementById('out').innerHTML = '<p>Hola desde JS</p>';</script>"
        "</body></html>";
    const JsRenderResult r = render_page_js(html, "https://example.test/");
    CHECK_MSG(r.ok, r.error);
    CHECK(r.scriptsRun >= 1);
    CHECK_MSG(r.html.find("Hola desde JS") != std::string::npos, r.html);
}

NEXUS_TEST(js_drains_promises_and_timers) {
    const std::string html =
        "<html><body><script>"
        "Promise.resolve().then(function(){"
        "  var p = document.createElement('p');"
        "  p.textContent = 'cadena asincrona';"
        "  document.body.appendChild(p);"
        "});"
        "setTimeout(function(){ document.body.appendChild(document.createElement('span')).textContent='temporizador'; }, 10);"
        "</script></body></html>";
    const JsRenderResult r = render_page_js(html, "https://example.test/");
    CHECK_MSG(r.ok, r.error);
    CHECK_MSG(r.html.find("cadena asincrona") != std::string::npos, r.html);
    CHECK_MSG(r.html.find("temporizador") != std::string::npos, r.html);
}

NEXUS_TEST(js_selector_and_class_list) {
    const std::string html =
        "<html><body>"
        "<div class='card featured' data-kind='a'><span>uno</span></div>"
        "<div class='card'><span>dos</span></div>"
        "<script>"
        "var first = document.querySelector('.card.featured');"
        "first.classList.remove('featured');"
        "first.classList.add('done');"
        "var all = document.querySelectorAll('div.card span');"
        "document.body.setAttribute('data-count', String(all.length));"
        "</script></body></html>";
    const JsRenderResult r = render_page_js(html, "https://example.test/");
    CHECK_MSG(r.ok, r.error);
    CHECK(r.html.find("card done") != std::string::npos);
    CHECK(r.html.find("data-count=\"2\"") != std::string::npos);
}

NEXUS_TEST(js_survives_a_throwing_script) {
    const std::string html =
        "<html><body><div id='x'></div>"
        "<script>throw new Error('boom');</script>"
        "<script>document.getElementById('x').textContent='sigo vivo';</script>"
        "</body></html>";
    const JsRenderResult r = render_page_js(html, "https://example.test/");
    CHECK_MSG(r.ok, r.error);
    CHECK(r.html.find("sigo vivo") != std::string::npos);
    CHECK(r.error.find("boom") != std::string::npos);
}
