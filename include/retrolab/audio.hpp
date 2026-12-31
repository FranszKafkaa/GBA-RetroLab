#pragma once
#include <cstddef>
#include <cstdint>
#include <array>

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
// Stereo signed 16-bit PCM on the GBA's default 32768 Hz sampling grid.
struct PcmFrame {
    static constexpr unsigned sample_rate = 32768;
    static constexpr unsigned cycles_per_frame = 512;
    static constexpr std::size_t capture_limit = 4096;
    int16_t left{}, right{};
    bool operator==(const PcmFrame&) const = default;
};
// Host reconstruction filter. Raw captured PCM remains unmodified.
class PlaybackFilter {
    struct Channel {
        double previous_input{}, previous_highpass{}, z1{}, z2{};
        int16_t process(int16_t input);
    };
    Channel left_, right_;

  public:
    PcmFrame process(PcmFrame input);
    void reset();
};
// Optional playback-only suppression of images above the source Nyquist band.
class SourceFilter {
    struct Coefficients { double b0{}, b1{}, b2{}, a1{}, a2{}; };
    struct Channel {
        std::array<double, 2> z1{}, z2{};
        double process(double input, const std::array<Coefficients, 2>& sections);
    };
    std::array<Coefficients, 2> sections_{};
    Channel left_, right_;
    unsigned rate_{}, fade_{};
    bool active_{};

  public:
    void set_source_rate(unsigned rate);
    PcmFrame process(PcmFrame input);
    void reset();
};
} // namespace retro
