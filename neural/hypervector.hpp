#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace nexus::neural {

/// A bipolar hypervector (±1 per dimension): the distributed unit of the
/// sub-symbolic substrate. Two hypervectors are similar when they agree in
/// most dimensions, which is what gives the substrate generalization without
/// retraining anything.
///
/// Operations follow Vector Symbolic Architectures (VSA / HDC):
///   bind     - elementwise product, self-inverse (bind(bind(a,b),b) == a)
///   bundle   - majority vote, superposition of many vectors
///   permute  - cyclic shift, encodes order/roles
class HyperVector {
public:
    HyperVector() = default;
    explicit HyperVector(std::size_t dim);

    static HyperVector random(std::size_t dim, std::uint64_t seed);
    static std::uint64_t hash_text(const std::string& text);

    [[nodiscard]] std::size_t dim() const noexcept { return bits_.size(); }
    [[nodiscard]] bool empty() const noexcept { return bits_.empty(); }
    [[nodiscard]] std::int8_t at(std::size_t i) const noexcept { return bits_[i]; }
    [[nodiscard]] const std::vector<std::int8_t>& bits() const noexcept { return bits_; }

    /// Elementwise product. Self-inverse for bipolar vectors.
    [[nodiscard]] static HyperVector bind(const HyperVector& a, const HyperVector& b);
    /// Majority sum. Ties resolve to +1 so the result is deterministic.
    [[nodiscard]] static HyperVector bundle(const std::vector<HyperVector>& items);
    /// Cyclic shift by `shift` positions.
    [[nodiscard]] static HyperVector permute(const HyperVector& v, std::size_t shift);

    /// Cosine similarity in [-1, 1]. Returns 0 for incompatible dimensions.
    [[nodiscard]] double similarity(const HyperVector& other) const;

    /// Bit-packed binary form (4-byte little-endian dim header + payload).
    [[nodiscard]] std::string pack() const;
    [[nodiscard]] static HyperVector unpack(const std::string& blob);

    /// Flips `ratio` of the bits pseudo-randomly. Used to test noise tolerance.
    void apply_noise(double ratio, std::uint64_t seed);

    [[nodiscard]] static std::string to_hex(const std::string& raw);
    [[nodiscard]] static std::string from_hex(const std::string& hex);

private:
    std::vector<std::int8_t> bits_;
};

}  // namespace nexus::neural
