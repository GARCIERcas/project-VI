#include "../src/vi_guest_rect.h"

#include <algorithm>
#ifdef NDEBUG
#undef NDEBUG
#endif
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

    vi::RectDrawList draws{};
    const auto& stream = vi::rect_stream_overdraw;
    assert(vi::decode_rect_stream(stream.data(), stream.size(), draws));
    assert(draws.count == 3 && draws.draws[0] == vi::RectColor::cyan &&
           draws.draws[1] == vi::RectColor::cyan && draws.draws[2] == vi::RectColor::orange);
    const auto snapshot = draws;
    const auto reject_stream = [&](const std::uint8_t* bytes, std::size_t len) {
        assert(!vi::decode_rect_stream(bytes, len, draws));
        assert(draws.count == snapshot.count && draws.draws == snapshot.draws);
    };
    reject_stream(nullptr, stream.size());
    for (std::size_t n = 0; n < stream.size(); ++n) reject_stream(stream.data(), n);
    std::array<std::uint8_t, vi::rect_stream_overdraw.size() + 1> trailing_stream{};
    std::copy(stream.begin(), stream.end(), trailing_stream.begin());
    reject_stream(trailing_stream.data(), trailing_stream.size());
    for (const std::size_t i : {0, 1, 2, 3, 5, 6, 13}) {
        auto wrong = stream;
        wrong[i] = 0xff;
        reject_stream(wrong.data(), wrong.size());
    }
    auto unknown_version = stream;
    unknown_version[2] = 2;
    reject_stream(unknown_version.data(), unknown_version.size());

    // Give the parser complete data: the command budget, not truncation,
    // must reject this stream. Exactly the supported maximum remains valid.
    const auto ceiling = vi::max_rect_stream_records;
    std::array<std::uint8_t, 4 + 2 * (ceiling + 1)> over_budget{};
    over_budget[0] = 'V';
    over_budget[1] = 'S';
    over_budget[2] = 1;
    over_budget[3] = static_cast<std::uint8_t>(ceiling + 1);
    over_budget[4] = 1;
    for (std::size_t i = 6; i < over_budget.size(); i += 2)
        over_budget[i] = 2;
    reject_stream(over_budget.data(), over_budget.size());
    over_budget[3] = static_cast<std::uint8_t>(ceiling);
    vi::RectDrawList limit_draws{};
    assert(vi::decode_rect_stream(over_budget.data(), over_budget.size() - 2, limit_draws));
    assert(limit_draws.count == ceiling - 1);

    constexpr std::uint8_t before_color[]{'V', 'S', 1, 1, 2, 0};
    reject_stream(before_color, sizeof before_color);
    constexpr std::uint8_t no_draw[]{'V', 'S', 1, 1, 1, 0};
    reject_stream(no_draw, sizeof no_draw);
    constexpr std::uint8_t unfinished[]{'V', 'S', 1, 3, 1, 0, 2, 0, 1, 1};
    reject_stream(unfinished, sizeof unfinished);
    const auto& cyan = vi::rect_stream_cyan;
    assert(vi::decode_rect_stream(cyan.data(), cyan.size(), draws));
    assert(draws.count == 1 && draws.draws[0] == vi::RectColor::cyan);
}
