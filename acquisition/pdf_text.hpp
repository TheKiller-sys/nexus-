#pragma once

#include <cstddef>
#include <string>

namespace nexus::acquisition {

struct PdfExtractResult {
    bool ok{false};
    std::string text;
    std::size_t pages{0};
    std::size_t streamsDecoded{0};
    std::string error;
};

/// True when the bytes start with the PDF magic.
[[nodiscard]] bool looks_like_pdf(const std::string& data);

/// Extracts readable text from a PDF.
///
/// Supported: uncompressed and FlateDecode content streams, text-showing
/// operators (Tj, TJ, ' and "), per-font ToUnicode CMaps (bfchar/bfrange),
/// composite (Type0/Identity-H) fonts and the WinAnsi fallback. Not supported:
/// encrypted PDFs, image-only pages (no OCR) and Form XObjects that are never
/// drawn by a page.
[[nodiscard]] PdfExtractResult extract_pdf_text(const std::string& pdf,
                                                std::size_t maxChars = 200000);

}  // namespace nexus::acquisition
