#include "retrolab/audio_explorer.hpp"
#include <algorithm>
#include <stdexcept>

namespace retro {
void AudioClip::append(std::span<const PcmFrame> samples) {
    if (samples.size() > capacity_) samples = samples.last(capacity_);
    while (frames_.size() + samples.size() > capacity_) frames_.pop_front();
    frames_.insert(frames_.end(), samples.begin(), samples.end());
}
void AudioClip::observe(std::span<const DirectSoundEvent> events) {
    for (const auto& e : events) {
        if (e.channel >= channels_.size()) continue;
        auto& ch = channels_[e.channel];
        if (ch.events && e.cycle > ch.last_cycle)
            ch.rate = unsigned(16777216ull / (e.cycle - ch.last_cycle));
        ch.last_cycle = e.cycle;
        ch.events++;
        ch.underflows += e.underflow;
        ch.timer = e.timer;
        ch.sample = e.sample;
        ch.fifo_level = e.fifo_level;
    }
}
void AudioClip::discontinuity() {
    frames_.clear();
    channels_ = {};
}
std::vector<uint8_t> AudioClip::wav() const {
    if (frames_.size() > (UINT32_MAX - 36u) / 4u) throw std::length_error("WAV too large");
    std::vector<uint8_t> out;
    out.reserve(44 + 4 * frames_.size());
    auto tag = [&](const char* s) { for (unsigned i=0;i<4;++i) out.push_back(uint8_t(s[i])); };
    auto integer = [&](uint32_t value, unsigned bytes) {
        for(unsigned i=0;i<bytes;++i) out.push_back(uint8_t(value>>(8*i)));
    };
    const uint32_t length = uint32_t(frames_.size()*4);
    tag("RIFF"); integer(length+36,4); tag("WAVE"); tag("fmt ");
    integer(16,4); integer(1,2); integer(2,2);
    integer(PcmFrame::sample_rate,4); integer(PcmFrame::sample_rate*4,4);
    integer(4,2); integer(16,2); tag("data"); integer(length,4);
    for (auto f : frames_) { integer(uint16_t(f.left),2); integer(uint16_t(f.right),2); }
    return out;
}
} // namespace retro
