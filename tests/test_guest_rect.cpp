#include "../src/vi_guest_rect.h"

#include <algorithm>
#include <cassert>

int main() {
    vi::HostTriangles out{};
    const auto p = vi::center_rect_packet;
    assert(vi::decode_guest_rect(p.data(), p.size(), out));
    const vi::HostTriangles expected{{
        {-.5f, .5f}, {-.5f, -.5f}, {.5f, -.5f},
        {-.5f, .5f}, {.5f, -.5f}, {.5f, .5f}
    }};
    const auto unchanged = [&] {
        assert(std::equal(out.begin(), out.end(), expected.begin(),
            [](vi::VertexXY a, vi::VertexXY b) { return a.x == b.x && a.y == b.y; }));
    };
    unchanged();
    const auto rejects = [&](const std::uint8_t* bytes, std::size_t len) {
        assert(!vi::decode_guest_rect(bytes, len, out));
        unchanged();
    };
    rejects(nullptr, p.size());
    for (std::size_t n = 0; n < p.size(); ++n) rejects(p.data(), n);
    std::array<std::uint8_t, vi::rect_packet_size + 1> trailing{};
    std::copy(p.begin(), p.end(), trailing.begin());
    rejects(trailing.data(), trailing.size());
    for (std::size_t i = 0; i < 4; ++i) {
        auto wrong = p;
        wrong[i] ^= 0x80;
        rejects(wrong.data(), wrong.size());
    }
    const auto rejects_x = [&](std::uint8_t b2, std::uint8_t b3) {
        auto wrong = p;
        wrong[6] = b2;
        wrong[7] = b3;
        rejects(wrong.data(), wrong.size());
    };
    rejects_x(0x80, 0x7f); // +infinity
    rejects_x(0xc0, 0x7f); // quiet NaN
    rejects_x(0x00, 0x40); // x = 2 outside clip-space
    auto derived_oob = p;
    derived_oob[14] = 0x80; // v1.x = -1
    derived_oob[19] = 0x3f;
    derived_oob[18] = 0x80; // v1.y = +1
    derived_oob[7] = 0x3f; // v0.x = +.5, v3.x = 2
    rejects(derived_oob.data(), derived_oob.size());
    auto degenerate = p;
    std::copy_n(p.begin() + 4, 8, degenerate.begin() + 12);
    rejects(degenerate.data(), degenerate.size());
}
