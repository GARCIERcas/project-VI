#include "vi_guest_clock.h"
#include <limits>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace vi::guest_clock {
bool elapsed_nanoseconds(std::int64_t first, std::int64_t last,
                         std::int64_t ticks_per_second,
                         std::int64_t& nanoseconds) noexcept {
    if (last < first || ticks_per_second <= 0) return false;
    constexpr std::uint64_t scale = 1'000'000'000;
    constexpr auto max = static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)());
    // Unsigned subtraction represents the exact nonnegative difference,
    // including the full signed endpoint range.
    const auto ticks = static_cast<std::uint64_t>(last) - static_cast<std::uint64_t>(first);
    const auto frequency = static_cast<std::uint64_t>(ticks_per_second);
    const auto whole = ticks / frequency;
    if (whole > max / scale) return false;
    const auto base = whole * scale;
    auto remainder = ticks % frequency;
    std::uint64_t fraction = 0;
    // Generate nine decimal digits, accumulating 10*r modulo frequency
    // without forming the potentially overflowing product.
    for (unsigned i = 0; i != 9; ++i) {
        std::uint64_t next = 0;
        const auto room = frequency - remainder;
        unsigned digit = 0;
        for (unsigned j = 0; j != 10; ++j) {
            if (next >= room) {
                next -= room;
                ++digit;
            } else {
                next += remainder;
            }
        }
        fraction = fraction * 10 + digit;
        remainder = next;
    }
    if (fraction > max - base) return false;
    nanoseconds = static_cast<std::int64_t>(base + fraction);
    return true;
}

bool query_counter(std::int64_t& ticks) noexcept {
#ifdef _WIN32
    LARGE_INTEGER value{};
    if (!::QueryPerformanceCounter(&value)) return false;
    ticks = value.QuadPart;
    return true;
#else
    (void)ticks;
    return false;
#endif
}

bool query_frequency(std::int64_t& ticks_per_second) noexcept {
#ifdef _WIN32
    LARGE_INTEGER value{};
    if (!::QueryPerformanceFrequency(&value) || value.QuadPart <= 0) return false;
    ticks_per_second = value.QuadPart;
    return true;
#else
    (void)ticks_per_second;
    return false;
#endif
}
}
