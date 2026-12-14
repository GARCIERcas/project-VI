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

// Synthetic draw stream for one already-validated rectangle:
// 'V', 'S', version 1, record count; then two-byte (opcode, argument)
// records. SetColor (1) takes palette index 0/1; Draw (2) takes zero and
// uses the current color. Each stream has independent state.
inline constexpr std::size_t max_rect_stream_records = 16;
enum class RectColor : std::uint8_t { cyan, orange };
struct RectDrawList {
    std::array<RectColor, max_rect_stream_records> draws{};
    std::size_t count = 0;
};

inline bool decode_rect_stream(const std::uint8_t* bytes, std::size_t size,
                               RectDrawList& output) noexcept {
    constexpr std::size_t header = 4;
    if (!bytes || size < header || bytes[0] != 'V' || bytes[1] != 'S' ||
        bytes[2] != 1 || bytes[3] == 0 || bytes[3] > max_rect_stream_records ||
        size != header + 2u * bytes[3])
        return false;
    RectDrawList decoded{};
    RectColor color{};
    bool dirty = false;
    bool bound = false;
    for (std::size_t i = header; i < size; i += 2) {
        const auto opcode = bytes[i], argument = bytes[i + 1];
        if (opcode == 1 && argument <= 1) {
            color = static_cast<RectColor>(argument);
            bound = true;
            dirty = true;
        } else if (opcode == 2 && argument == 0 && bound) {
            decoded.draws[decoded.count++] = color;
            dirty = false;
        } else {
            return false;
        }
    }
    if (!decoded.count || dirty) return false;
    output = decoded;
    return true;
}

inline constexpr std::array<std::uint8_t, 8> rect_stream_cyan{
    'V', 'S', 1, 2, 1, 0, 2, 0
};
inline constexpr std::array<std::uint8_t, 14> rect_stream_overdraw{
    'V', 'S', 1, 5, 1, 0, 2, 0, 2, 0, 1, 1, 2, 0
};
} // namespace vi
#endif
