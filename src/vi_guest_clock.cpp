#include "vi_guest_clock.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace vi::guest_clock {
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
