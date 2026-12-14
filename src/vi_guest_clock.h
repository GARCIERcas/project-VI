#pragma once

#include <cstdint>

namespace vi::guest_clock {
// Host counter ticks, not wall time or an Xbox hardware-register ABI.
// Functions leave their output unchanged on failure.
bool query_counter(std::int64_t& ticks) noexcept;
bool query_frequency(std::int64_t& ticks_per_second) noexcept;
}
