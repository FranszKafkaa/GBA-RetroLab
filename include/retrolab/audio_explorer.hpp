#pragma once
#include "retrolab/audio.hpp"
#include <deque>
#include <span>
#include <vector>

namespace retro {
// A bounded local capture independent of host playback. Discontinuities
// intentionally discard the old clip rather than invent missing samples.
class AudioClip {
public:
    struct Channel {
        uint64_t events{}, underflows{}, last_cycle{};
        unsigned rate{}, timer{}, fifo_level{};
        int sample{};
    };
    explicit AudioClip(size_t capacity = 4 * PcmFrame::sample_rate) : capacity_(capacity) {}
    void append(std::span<const PcmFrame>);
    void observe(std::span<const DirectSoundEvent>);
    void discontinuity();
    std::vector<PcmFrame> samples() const { return {frames_.begin(), frames_.end()}; }
    const auto& channels() const { return channels_; }
    size_t size() const { return frames_.size(); }
    std::vector<uint8_t> wav() const;
private:
    size_t capacity_;
    std::deque<PcmFrame> frames_;
    std::array<Channel,2> channels_{};
};
} // namespace retro
