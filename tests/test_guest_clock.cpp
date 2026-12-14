#include "../src/vi_guest_clock.h"

#include <cassert>
#include <cstdint>
#include <cstdio>

int main() {
    using vi::guest_clock::query_counter;
    using vi::guest_clock::query_frequency;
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
