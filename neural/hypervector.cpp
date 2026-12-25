#include "neural/hypervector.hpp"

#include <algorithm>
#include <cstddef>

namespace nexus::neural {
namespace {

std::uint64_t splitmix64(std::uint64_t& state) {
    std::uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

}  // namespace

HyperVector::HyperVector(std::size_t dim) : bits_(dim, 1) {}

std::uint64_t HyperVector::hash_text(const std::string& text) {
    std::uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : text) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    return h;
}

HyperVector HyperVector::random(std::size_t dim, std::uint64_t seed) {
    HyperVector out(dim);
    if (dim == 0) return out;
    std::uint64_t state = seed ^ 0x243F6A8885A308D3ULL;
    std::uint64_t block = 0;
    std::size_t used = 64;
    for (std::size_t i = 0; i < dim; ++i) {
        if (used == 64) {
            block = splitmix64(state);
            used = 0;
        }
        out.bits_[i] = ((block >> used) & 1ULL) ? 1 : -1;
        ++used;
    }
    return out;
}

HyperVector HyperVector::bind(const HyperVector& a, const HyperVector& b) {
    if (a.empty() || b.empty() || a.dim() != b.dim()) return {};
    HyperVector out(a.dim());
    for (std::size_t i = 0; i < a.dim(); ++i) out.bits_[i] = static_cast<std::int8_t>(a.bits_[i] * b.bits_[i]);
    return out;
}

HyperVector HyperVector::bundle(const std::vector<HyperVector>& items) {
    if (items.empty()) return {};
    std::size_t dim = 0;
    for (const auto& v : items) {
        if (!v.empty()) {
            dim = v.dim();
            break;
        }
    }
    if (dim == 0) return {};

    std::vector<int> acc(dim, 0);
    std::size_t used = 0;
    for (const auto& v : items) {
        if (v.dim() != dim) continue;
        ++used;
        for (std::size_t i = 0; i < dim; ++i) acc[i] += v.bits_[i];
    }
    if (used == 0) return {};

    HyperVector out(dim);
    for (std::size_t i = 0; i < dim; ++i) out.bits_[i] = acc[i] >= 0 ? 1 : -1;
    return out;
}

HyperVector HyperVector::permute(const HyperVector& v, std::size_t shift) {
    const std::size_t dim = v.dim();
    if (dim == 0) return {};
    HyperVector out(dim);
    const std::size_t s = shift % dim;
    for (std::size_t i = 0; i < dim; ++i) {
        out.bits_[i] = v.bits_[(i + s) % dim];
    }
    return out;
}

double HyperVector::similarity(const HyperVector& other) const {
    const std::size_t dim = bits_.size();
    if (dim == 0 || other.bits_.size() != dim) return 0.0;
    long long dot = 0;
    for (std::size_t i = 0; i < dim; ++i) dot += static_cast<long long>(bits_[i]) * other.bits_[i];
    return static_cast<double>(dot) / static_cast<double>(dim);
}

std::string HyperVector::pack() const {
    const std::size_t dim = bits_.size();
    std::string out;
    out.resize(4 + (dim + 7) / 8, '\0');
    out[0] = static_cast<char>(dim & 0xFF);
    out[1] = static_cast<char>((dim >> 8) & 0xFF);
    out[2] = static_cast<char>((dim >> 16) & 0xFF);
    out[3] = static_cast<char>((dim >> 24) & 0xFF);
    for (std::size_t i = 0; i < dim; ++i) {
        if (bits_[i] > 0) {
            out[4 + i / 8] = static_cast<char>(static_cast<unsigned char>(out[4 + i / 8]) | (1u << (i % 8)));
        }
    }
    return out;
}

HyperVector HyperVector::unpack(const std::string& blob) {
    if (blob.size() < 4) return {};
    const std::size_t dim = static_cast<unsigned char>(blob[0]) |
                            (static_cast<std::size_t>(static_cast<unsigned char>(blob[1])) << 8) |
                            (static_cast<std::size_t>(static_cast<unsigned char>(blob[2])) << 16) |
                            (static_cast<std::size_t>(static_cast<unsigned char>(blob[3])) << 24);
    const std::size_t need = 4 + (dim + 7) / 8;
    if (blob.size() < need || dim == 0) return {};
    HyperVector out(dim);
    for (std::size_t i = 0; i < dim; ++i) {
        const unsigned char byte = static_cast<unsigned char>(blob[4 + i / 8]);
        out.bits_[i] = ((byte >> (i % 8)) & 1u) ? 1 : -1;
    }
    return out;
}

void HyperVector::apply_noise(double ratio, std::uint64_t seed) {
    if (bits_.empty()) return;
    const double clamped = std::clamp(ratio, 0.0, 1.0);
    std::uint64_t state = seed ^ 0x13198A2E03707344ULL;
    for (std::size_t i = 0; i < bits_.size(); ++i) {
        const std::uint64_t r = splitmix64(state);
        const double unit = static_cast<double>(r >> 11) / static_cast<double>(1ULL << 53);
        if (unit < clamped) bits_[i] = static_cast<std::int8_t>(-bits_[i]);
    }
}

std::string HyperVector::to_hex(const std::string& raw) {
    static const char* kHex = "0123456789abcdef";
    std::string out;
    out.reserve(raw.size() * 2);
    for (unsigned char c : raw) {
        out.push_back(kHex[c >> 4]);
        out.push_back(kHex[c & 0x0F]);
    }
    return out;
}

std::string HyperVector::from_hex(const std::string& hex) {
    auto val = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    std::string out;
    out.reserve(hex.size() / 2);
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
        const int hi = val(hex[i]);
        const int lo = val(hex[i + 1]);
        if (hi < 0 || lo < 0) break;
        out.push_back(static_cast<char>((hi << 4) | lo));
    }
    return out;
}

}  // namespace nexus::neural
