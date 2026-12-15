#pragma once

#include <cstdint>

namespace vi::guest_clock {
// Host counter ticks, not wall time or an Xbox hardware-register ABI.
// Functions leave their output unchanged on failure.
bool query_counter(std::int64_t& ticks) noexcept;
bool query_frequency(std::int64_t& ticks_per_second) noexcept;
// Converts an ordered pair of samples using positive frequency, rounding down.
// Returns false (without changing nanoseconds) for invalid input or overflow.
bool elapsed_nanoseconds(std::int64_t first, std::int64_t last,
                         std::int64_t ticks_per_second,
                         std::int64_t& nanoseconds) noexcept;
}
