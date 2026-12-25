#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace nexus::acquisition {

/// Inflates a raw DEFLATE stream (RFC 1951, no zlib header).
/// Returns false on malformed input; `out` holds whatever was decoded.
[[nodiscard]] bool raw_inflate(const std::uint8_t* data, std::size_t len, std::string& out,
                               std::size_t maxOut = 64 * 1024 * 1024);

/// Inflates a zlib stream (RFC 1950: 2-byte header + DEFLATE + Adler-32).
[[nodiscard]] bool zlib_inflate(const std::string& input, std::string& out,
                                std::size_t maxOut = 64 * 1024 * 1024);

}  // namespace nexus::acquisition
