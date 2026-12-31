#pragma once
#include <cstddef>
#include <cstdint>

namespace retro {
// One observed Direct Sound timer overflow, before mixing or resampling.
// Cycles refer to the emulated Bus clock, not the host's audio device.
struct DirectSoundEvent {
    static constexpr std::size_t capture_limit = 4096;
    uint64_t cycle{};
    uint8_t channel{}, timer{}; // A=0, B=1; timer 0 or 1.
    int8_t sample{};           // signed PCM, including the held sample on underflow.
    uint8_t fifo_level{};
    bool underflow{}, refill_requested{};
    bool operator==(const DirectSoundEvent&) const = default;
};
} // namespace retro
