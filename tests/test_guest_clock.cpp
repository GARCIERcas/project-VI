#include "../src/vi_guest_clock.h"

#ifdef NDEBUG
#undef NDEBUG // Tests keep assertions active in optimized builds.
#endif
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <limits>

int main() {
    using vi::guest_clock::elapsed_nanoseconds;
    using vi::guest_clock::query_counter;
    using vi::guest_clock::query_frequency;
    constexpr auto hi = (std::numeric_limits<std::int64_t>::max)();
    constexpr auto lo = (std::numeric_limits<std::int64_t>::min)();
    constexpr std::int64_t billion = 1'000'000'000;
    std::int64_t ns = -42;
    assert(!elapsed_nanoseconds(2, 1, 1, ns) && ns == -42);
    assert(!elapsed_nanoseconds(1, 2, 0, ns) && ns == -42);
    assert(!elapsed_nanoseconds(1, 2, -1, ns) && ns == -42);
    assert(!elapsed_nanoseconds(0, hi, 1, ns) && ns == -42);
    assert(!elapsed_nanoseconds(-1, hi, billion, ns) && ns == -42);
    assert(elapsed_nanoseconds(0, hi, billion, ns) && ns == hi);
    assert(elapsed_nanoseconds(lo, hi, hi, ns) && ns == 2 * billion);
    assert(elapsed_nanoseconds(0, hi - 1, hi, ns) && ns == billion - 1);
    assert(elapsed_nanoseconds(-1, 0, 3, ns) && ns == 333'333'333);
    assert(elapsed_nanoseconds(10, 11, 4, ns) && ns == 250'000'000);
    assert(elapsed_nanoseconds(0, 1, hi, ns) && ns == 0);
    assert(elapsed_nanoseconds(lo, lo, 1, ns) && ns == 0);
    std::puts("PASS: checked and rounded elapsed nanoseconds");
    std::int64_t first = -2, second = -1;
#ifdef _WIN32
    assert(query_frequency(first));
    assert(query_frequency(second));
    assert(first > 0 && first == second);
    assert(query_counter(first));
    for (unsigned i = 0; i != 128; ++i) {
        assert(query_counter(second));
        assert(second >= first);
        first = second;
    }
    std::puts("PASS: positive stable Windows frequency and monotonic host ticks");
#else
    assert(!query_counter(first) && first == -2);
    assert(!query_frequency(second) && second == -1);
    std::puts("PASS: unsupported host leaves clock outputs unchanged");
#endif
}
