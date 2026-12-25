#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace nexus::acquisition {

/// Result of fetching one URL.
struct FetchResult {
    bool ok{false};
    int status{0};
    std::string body;
    std::string error;
    /// Content-Type header as sent by the server ("" when absent).
    std::string contentType;
    /// URL after following redirects; equals the input when there were none.
    std::string finalUrl;
};

/// Fetches a URL over HTTPS/HTTP using the platform stack (WinHTTP on Windows,
/// raw sockets elsewhere). Blocks; call it from a worker thread.
/// `maxBytes` caps the response size so a huge page cannot exhaust memory.
[[nodiscard]] FetchResult fetch_url(const std::string& url, int timeoutMs = 15000,
                                    std::size_t maxBytes = 2 * 1024 * 1024);

/// Strips HTML tags/scripts/styles and collapses whitespace. Enough to turn a
/// page or an RSS item into plain prose; not a general HTML parser.
[[nodiscard]] std::string html_to_text(const std::string& html);

/// Splits plain text into candidate factual sentences. Filters out fragments
/// that cannot be interpreted (too short, no letters, code-ish).
[[nodiscard]] std::vector<std::string> extract_sentences(const std::string& text,
                                                          std::size_t maxSentences = 60);

/// Stable content hash used to skip documents that were already ingested.
[[nodiscard]] std::string content_hash(const std::string& text);

/// One thing found on the web and optionally taught to the system.
struct ExtractedFact {
    std::string url;
    std::string sentence;
    bool learned{false};
    std::string note;
};

/// What one acquisition cycle did. Surfaced by the CLI and the HTTP endpoint so
/// the user can see exactly what was pulled and what the system made of it.
struct AcquisitionReport {
    std::size_t urlsTried{0};
    std::size_t urlsFetched{0};
    std::size_t documentsSkipped{0};
    std::size_t sentencesConsidered{0};
    std::size_t factsLearned{0};
    /// Documents served as PDF and decoded with the built-in extractor.
    std::size_t pdfDocuments{0};
    /// Pages whose scripts were executed before extracting text.
    std::size_t jsRendered{0};
    /// Optimisation steps the language model trained on what was read.
    std::size_t lmSteps{0};
    std::vector<ExtractedFact> facts;
    std::vector<std::string> errors;

    [[nodiscard]] std::string summary() const;
};

}  // namespace nexus::acquisition
