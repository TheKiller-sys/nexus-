#include "acquisition/web_cycle.hpp"

#include "acquisition/js_runtime.hpp"
#include "acquisition/pdf_text.hpp"
#include "core/nexus.hpp"
#include "infrastructure/clock.hpp"
#include "infrastructure/log.hpp"
#include "storage/sqlite_store.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <thread>

namespace nexus::acquisition {
namespace {

std::string lowered(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool contains(const std::string& haystack, const char* needle) {
    return haystack.find(needle) != std::string::npos;
}

/// True when the bytes look like an HTML document regardless of the header.
bool looks_like_html(const std::string& body) {
    const std::string head = lowered(body.substr(0, 512));
    return contains(head, "<html") || contains(head, "<!doctype html") || contains(head, "<body");
}

/// Turns a fetched document into plain text, choosing the parser by content
/// type: PDF, HTML (rendering scripts when enabled) or raw text.
struct DecodedDocument {
    std::string text;
    bool pdf{false};
    bool jsRendered{false};
    std::string error;
};

DecodedDocument decode_document(const FetchResult& fetched, bool renderJs) {
    DecodedDocument doc;
    const std::string contentType = lowered(fetched.contentType);

    const bool isPdf = contains(contentType, "application/pdf") || looks_like_pdf(fetched.body);
    if (isPdf) {
        const PdfExtractResult pdf = extract_pdf_text(fetched.body);
        doc.pdf = true;
        if (!pdf.ok) {
            doc.error = "PDF: " + pdf.error;
            return doc;
        }
        doc.text = pdf.text;
        return doc;
    }

    const bool isHtml = contains(contentType, "text/html") ||
                        contains(contentType, "application/xhtml") || contentType.empty() ||
                        looks_like_html(fetched.body);
    if (!isHtml) {
        doc.text = fetched.body;  // text/plain or anything already readable
        return doc;
    }

    std::string html = fetched.body;
    if (renderJs && contains(lowered(html), "<script") && js_engine_info().available) {
        const std::string base =
            fetched.finalUrl.empty() ? std::string() : fetched.finalUrl;
        const JsRenderResult rendered = render_page_js(html, base);
        if (rendered.ok && !rendered.html.empty()) {
            html = rendered.html;
            doc.jsRendered = true;
        }
    }
    doc.text = html_to_text(html);
    return doc;
}

}  // namespace

WebCycle::WebCycle(Nexus& nexus, storage::SqliteStore* store)
    : nexus_(nexus), store_(store) {}

AcquisitionReport WebCycle::run(const std::vector<std::string>& urls,
                                std::size_t maxSentencesPerDocument) {
    AcquisitionReport report;

    for (const std::string& url : urls) {
        if (url.empty()) continue;
        ++report.urlsTried;

        const FetchResult fetched = fetch_url(url);
        if (!fetched.ok) {
            report.errors.push_back(url + ": " + fetched.error);
            continue;
        }
        ++report.urlsFetched;

        const DecodedDocument decoded = decode_document(fetched, renderJs_);
        if (!decoded.error.empty()) {
            report.errors.push_back(url + ": " + decoded.error);
            continue;
        }
        if (decoded.pdf) ++report.pdfDocuments;
        if (decoded.jsRendered) ++report.jsRendered;

        std::string plain = decoded.text;
        const std::string hash = content_hash(plain);
        if (store_ && store_->is_open() && store_->has_web_document(hash)) {
            ++report.documentsSkipped;
            continue;
        }

        const auto sentences = extract_sentences(plain, maxSentencesPerDocument);
        int learnedHere = 0;
        for (const std::string& sentence : sentences) {
            ++report.sentencesConsidered;
            const Nexus::LearningResult lr = nexus_.learn(sentence);
            ExtractedFact fact;
            fact.url = url;
            fact.sentence = sentence;
            fact.learned = lr.understood;
            fact.note = lr.note;
            if (lr.understood) {
                ++learnedHere;
            }
            report.facts.push_back(std::move(fact));
        }
        report.factsLearned += static_cast<std::size_t>(learnedHere);

        // The language model trains on everything that was read: this is how
        // the system learns to speak about what it learns.
        if (!plain.empty()) {
            const lm::TrainReport lmReport =
                nexus_.lm_train(plain, /*epochs=*/1, /*window=*/16, /*maxSteps=*/150);
            report.lmSteps += lmReport.steps;
        }

        if (store_ && store_->is_open()) {
            store_->record_web_document(url, "", hash, learnedHere, now_ms());
            store_->log_event("web_document", url + " -> " + std::to_string(learnedHere) +
                                                  " frases", now_ms());
        }
        log_info("web", "adquirido " + url + ": " + std::to_string(learnedHere) + "/" +
                            std::to_string(sentences.size()) + " frases" +
                            (decoded.pdf ? " (pdf)" : "") +
                            (decoded.jsRendered ? " (js)" : ""));
    }
    return report;
}

void WebCycle::run_periodic(const std::vector<std::string>& urls, int intervalMinutes,
                            std::atomic<bool>* stop, std::size_t maxSentencesPerDocument) {
    if (intervalMinutes < 1) intervalMinutes = 1;
    const auto interval = std::chrono::minutes(intervalMinutes);
    auto nextRun = std::chrono::steady_clock::now();

    while (!stop || !stop->load()) {
        const AcquisitionReport report = run(urls, maxSentencesPerDocument);
        log_info("web", "ciclo de adquisición: " + report.summary());

        // Sleep in one-second slices so stop() is honoured promptly.
        const auto deadline = nextRun + interval;
        while (std::chrono::steady_clock::now() < deadline) {
            if (stop && stop->load()) return;
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        nextRun = deadline;
    }
}

}  // namespace nexus::acquisition
