#ifndef VI_GUEST_RECT_H
#define VI_GUEST_RECT_H

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace vi {
struct VertexXY { float x; float y; };
using HostTriangles = std::array<VertexXY, 6>;

// Project VI synthetic wire format, NOT the Xbox ABI:
// 'V', 'I', version 1, rectangle opcode 1, then three XY binary32 pairs
// in little-endian order (v0, v1, v2 in perimeter order). v1 is the shared
// corner; v3 is extrapolated from v0 + v2 - v1. Coordinates are clip-space.
inline constexpr std::size_t rect_packet_size = 28;
inline constexpr std::array<std::uint8_t, rect_packet_size> center_rect_packet{
    'V', 'I', 1, 1,
    0, 0, 0, 0xbf, 0, 0, 0, 0x3f,
    0, 0, 0, 0xbf, 0, 0, 0, 0xbf,
    0, 0, 0, 0x3f, 0, 0, 0, 0xbf
};

inline float rect_float_le(const std::uint8_t* p) noexcept {
    static_assert(sizeof(float) == sizeof(std::uint32_t));
    static_assert(std::numeric_limits<float>::is_iec559);
    const auto bits = std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
        (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

// Reject unknown/malformed commands; never touch output on failure.
inline bool decode_guest_rect(const std::uint8_t* bytes, std::size_t size,
                              HostTriangles& output) noexcept {
    if (!bytes || size != rect_packet_size || bytes[0] != 'V' || bytes[1] != 'I' ||
        bytes[2] != 1 || bytes[3] != 1)
        return false;
    const auto valid = [](VertexXY v) {
        return std::isfinite(v.x) && std::isfinite(v.y) &&
            v.x >= -1.f && v.x <= 1.f && v.y >= -1.f && v.y <= 1.f;
    };
    const auto vertex = [bytes](std::size_t i) {
        const auto* p = bytes + 4 + 8 * i;
        return VertexXY{rect_float_le(p), rect_float_le(p + 4)};
    };
    const auto a = vertex(0), b = vertex(1), c = vertex(2);
    if (!valid(a) || !valid(b) || !valid(c)) return false;
    const VertexXY d{a.x + c.x - b.x, a.y + c.y - b.y};
    if (!valid(d)) return false;
    const double area = (double(b.x) - a.x) * (double(c.y) - a.y) -
                        (double(b.y) - a.y) * (double(c.x) - a.x);
    if (area == 0) return false;
    output = {a, b, c, a, c, d};
    return true;
}
} // namespace vi
#endif
