#include "acquisition/inflate.hpp"

#include <cstring>
#include <vector>

namespace nexus::acquisition {
namespace {

/// LSB-first bit reader over a byte range (the bit order DEFLATE uses).
class BitReader {
public:
    BitReader(const std::uint8_t* data, std::size_t len) : data_(data), len_(len) {}

    int bit() {
        if (bitsLeft_ == 0) {
            if (pos_ >= len_) { overrun_ = true; return 0; }
            buffer_ = data_[pos_++];
            bitsLeft_ = 8;
        }
        const int b = static_cast<int>(buffer_ & 1u);
        buffer_ >>= 1;
        --bitsLeft_;
        return b;
    }

    int bits(int count) {
        int value = 0;
        for (int i = 0; i < count; ++i) value |= bit() << i;
        return value;
    }

    void align_to_byte() {
        bitsLeft_ = 0;
        buffer_ = 0;
    }

    bool overrun() const { return overrun_; }
    std::size_t raw_pos() const { return pos_; }

    /// Reads a byte after byte-alignment; advances the underlying pointer.
    bool read_aligned_byte(std::uint8_t& out) {
        align_to_byte();
        if (pos_ >= len_) { overrun_ = true; return false; }
        out = data_[pos_++];
        return true;
    }

private:
    const std::uint8_t* data_;
    std::size_t len_;
    std::size_t pos_{0};
    unsigned buffer_{0};
    int bitsLeft_{0};
    bool overrun_{false};
};

struct Huffman {
    int count[16]{};
    int symbols[320]{};
};

int decode_symbol(BitReader& br, const Huffman& h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; ++len) {
        code |= br.bit();
        if (br.overrun()) return -1;
        const int count = h.count[len];
        if (code - count < first) return h.symbols[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

/// Builds the canonical Huffman tables from code lengths.
bool build_huffman(Huffman& h, const int* lengths, int numSymbols) {
    std::memset(h.count, 0, sizeof(h.count));
    std::memset(h.symbols, 0, sizeof(h.symbols));
    for (int i = 0; i < numSymbols; ++i) {
        if (lengths[i] < 0 || lengths[i] > 15) return false;
        ++h.count[lengths[i]];
    }
    if (h.count[0] == numSymbols) return true;  // no codes: valid for empty tables

    int offsets[16]{};
    int total = 0;
    for (int len = 1; len <= 15; ++len) {
        offsets[len] = total;
        total += h.count[len];
    }
    // count[0] is not part of the canonical ordering.
    for (int i = 0; i < numSymbols; ++i) {
        const int len = lengths[i];
        if (len != 0) h.symbols[offsets[len]++] = i;
    }
    return true;
}

constexpr int kLenBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                              31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr int kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2,  2,
                               2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr int kDistBase[30] = {1,    2,    3,    4,    5,    7,     9,     13,    17,  25,
                               33,   49,   65,   97,   129,  193,   257,   385,   513, 769,
                               1025, 1537, 2049, 3073, 4097, 6145,  8193,  12289, 16385, 24577};
constexpr int kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
constexpr int kCodeLengthOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

bool inflate_block_huffman(BitReader& br, std::string& out, const Huffman& litlen,
                           const Huffman& dist, std::size_t maxOut) {
    for (;;) {
        const int symbol = decode_symbol(br, litlen);
        if (symbol < 0) return false;
        if (symbol < 256) {
            if (out.size() >= maxOut) return false;
            out.push_back(static_cast<char>(symbol));
            continue;
        }
        if (symbol == 256) return true;  // end of block

        const int lenIdx = symbol - 257;
        if (lenIdx < 0 || lenIdx >= 29) return false;
        const int length = kLenBase[lenIdx] + br.bits(kLenExtra[lenIdx]);

        const int distSymbol = decode_symbol(br, dist);
        if (distSymbol < 0 || distSymbol >= 30) return false;
        const int distance = kDistBase[distSymbol] + br.bits(kDistExtra[distSymbol]);
        if (distance <= 0 || static_cast<std::size_t>(distance) > out.size()) return false;

        for (int i = 0; i < length; ++i) {
            if (out.size() >= maxOut) return false;
            out.push_back(out[out.size() - static_cast<std::size_t>(distance)]);
        }
    }
}

bool inflate_stored(BitReader& br, std::string& out, std::size_t maxOut) {
    br.align_to_byte();
    std::uint8_t lo = 0, hi = 0;
    if (!br.read_aligned_byte(lo) || !br.read_aligned_byte(hi)) return false;
    const std::size_t len = static_cast<std::size_t>(lo) | (static_cast<std::size_t>(hi) << 8);
    std::uint8_t nlo = 0, nhi = 0;
    if (!br.read_aligned_byte(nlo) || !br.read_aligned_byte(nhi)) return false;
    const std::size_t nlen = static_cast<std::size_t>(nlo) | (static_cast<std::size_t>(nhi) << 8);
    if ((len ^ 0xFFFFu) != nlen) return false;
    if (out.size() + len > maxOut) return false;
    for (std::size_t i = 0; i < len; ++i) {
        std::uint8_t b = 0;
        if (!br.read_aligned_byte(b)) return false;
        out.push_back(static_cast<char>(b));
    }
    return true;
}

bool inflate_fixed(BitReader& br, std::string& out, std::size_t maxOut) {
    Huffman litlen, dist;
    int litlenLengths[288];
    for (int i = 0; i < 144; ++i) litlenLengths[i] = 8;
    for (int i = 144; i < 256; ++i) litlenLengths[i] = 9;
    for (int i = 256; i < 280; ++i) litlenLengths[i] = 7;
    for (int i = 280; i < 288; ++i) litlenLengths[i] = 8;
    if (!build_huffman(litlen, litlenLengths, 288)) return false;

    int distLengths[30];
    for (int i = 0; i < 30; ++i) distLengths[i] = 5;
    if (!build_huffman(dist, distLengths, 30)) return false;

    return inflate_block_huffman(br, out, litlen, dist, maxOut);
}

bool inflate_dynamic(BitReader& br, std::string& out, std::size_t maxOut) {
    const int nlen = br.bits(5) + 257;
    const int ndist = br.bits(5) + 1;
    const int ncode = br.bits(4) + 4;
    if (br.overrun() || nlen > 286 || ndist > 30) return false;

    int codeLengths[19]{};
    for (int i = 0; i < ncode; ++i) codeLengths[kCodeLengthOrder[i]] = br.bits(3);
    if (br.overrun()) return false;

    Huffman codeTable;
    if (!build_huffman(codeTable, codeLengths, 19)) return false;

    std::vector<int> lengths(static_cast<std::size_t>(nlen + ndist), 0);
    int index = 0;
    while (index < nlen + ndist) {
        const int symbol = decode_symbol(br, codeTable);
        if (symbol < 0) return false;
        if (symbol < 16) {
            lengths[static_cast<std::size_t>(index++)] = symbol;
            continue;
        }
        int repeat = 0;
        int value = 0;
        if (symbol == 16) {
            if (index == 0) return false;
            value = lengths[static_cast<std::size_t>(index - 1)];
            repeat = 3 + br.bits(2);
        } else if (symbol == 17) {
            repeat = 3 + br.bits(3);
        } else {
            repeat = 11 + br.bits(7);
        }
        if (br.overrun() || index + repeat > nlen + ndist) return false;
        while (repeat-- > 0) lengths[static_cast<std::size_t>(index++)] = value;
    }

    Huffman litlen, dist;
    if (!build_huffman(litlen, lengths.data(), nlen)) return false;
    if (!build_huffman(dist, lengths.data() + nlen, ndist)) return false;
    return inflate_block_huffman(br, out, litlen, dist, maxOut);
}

}  // namespace

bool raw_inflate(const std::uint8_t* data, std::size_t len, std::string& out, std::size_t maxOut) {
    if (!data || len == 0) return false;
    BitReader br(data, len);
    out.clear();

    for (;;) {
        const int finalBlock = br.bit();
        const int type = br.bits(2);
        if (br.overrun()) return false;
        bool ok = false;
        switch (type) {
            case 0: ok = inflate_stored(br, out, maxOut); break;
            case 1: ok = inflate_fixed(br, out, maxOut); break;
            case 2: ok = inflate_dynamic(br, out, maxOut); break;
            default: ok = false; break;
        }
        if (!ok) return false;
        if (finalBlock) return true;
    }
}

bool zlib_inflate(const std::string& input, std::string& out, std::size_t maxOut) {
    if (input.size() < 6) return false;
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(input.data());
    const std::uint8_t cmf = bytes[0];
    const std::uint8_t flg = bytes[1];
    if ((cmf & 0x0F) != 8) return false;                       // must be DEFLATE
    if (((static_cast<unsigned>(cmf) << 8) | flg) % 31 != 0) return false;  // header check
    if (flg & 0x20) return false;                              // preset dictionary unsupported

    const auto* payload = bytes + 2;
    const std::size_t payloadLen = input.size() - 6;  // strip header and Adler-32 trailer
    if (!raw_inflate(payload, payloadLen, out, maxOut)) return false;

    // Adler-32 check: a mismatch means the stream is corrupt.
    std::uint32_t a = 1, b = 0;
    for (unsigned char c : out) {
        a = (a + c) % 65521;
        b = (b + a) % 65521;
    }
    const std::uint32_t expected = (static_cast<std::uint32_t>(bytes[input.size() - 4]) << 24) |
                                   (static_cast<std::uint32_t>(bytes[input.size() - 3]) << 16) |
                                   (static_cast<std::uint32_t>(bytes[input.size() - 2]) << 8) |
                                   static_cast<std::uint32_t>(bytes[input.size() - 1]);
    return ((b << 16) | a) == expected;
}

}  // namespace nexus::acquisition
