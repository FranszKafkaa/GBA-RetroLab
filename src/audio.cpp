#include "retrolab/core.hpp"
#include <algorithm>

namespace retro {
void Bus::set_direct_sound_capture(bool enabled) {
    direct_sound_capture_ = enabled;
    clear_direct_sound_events();
}
void Bus::clear_direct_sound_events() {
    direct_sound_events_.clear();
    dropped_direct_sound_events_ = 0;
}

void Bus::set_pcm_capture(bool enabled) {
    pcm_capture_ = enabled;
    clear_pcm_frames();
    // Align output to the same global clock grid, also after a pause.
    next_pcm_cycle_ = cycles_ + PcmFrame::cycles_per_frame - cycles_ % PcmFrame::cycles_per_frame;
}
void Bus::clear_pcm_frames() {
    pcm_frames_.clear();
    dropped_pcm_frames_ = 0;
}
void Bus::mix_pcm_frame() {
    if (pcm_frames_.size() == PcmFrame::capture_limit) {
        ++dropped_pcm_frames_;
        return;
    }
    int left = 0, right = 0;
    if (sound_master_) {
        for (unsigned i = 0; i < fifo_.size(); ++i) {
            const int gain = (sound_control_ & (1u << (2 + i))) ? 128 : 64;
            const int sample = int8_t(fifo_[i].sample) * gain;
            if (sound_control_ & (1u << (8 + 4 * i)))
                right += sample;
            if (sound_control_ & (1u << (9 + 4 * i)))
                left += sample;
        }
    }
    pcm_frames_.push_back({int16_t(std::clamp(left, -32768, 32767)),
                           int16_t(std::clamp(right, -32768, 32767))});
}

void Bus::clock_fifo(unsigned timer, unsigned overflows, uint64_t cycle) {
    for (unsigned i = 0; i < fifo_.size(); ++i) {
        if (((sound_control_ >> (10 + 4 * i)) & 1) != timer)
            continue;
        auto& fifo = fifo_[i];
        const unsigned consumed = std::min(overflows, fifo.size);
        if (consumed) {
            fifo.head = (fifo.head + consumed) % fifo.bytes.size();
            fifo.sample = fifo.bytes[(fifo.head + fifo.bytes.size() - 1) % fifo.bytes.size()];
            fifo.size -= consumed;
        }
        bool refill_requested = false;
        if (fifo.size <= 16) {
            for (int n : {1, 2}) {
                auto& channel = dma_[n];
                if (!channel.running && (channel.control & 0xb000) == 0xb000 &&
                    channel.to == io_base + 0xa0 + 4 * i) {
                    refill_requested |= !channel.pending;
                    channel.pending = true;
                }
            }
        }
        // When capture is active, clock_fifo is invoked for one overflow.
        // An empty FIFO retains its previous sample; mark the underflow so
        // future mixers/debuggers can distinguish held from fresh output.
        if (direct_sound_capture_) {
            if (direct_sound_events_.size() == DirectSoundEvent::capture_limit) {
                ++dropped_direct_sound_events_;
            } else {
                direct_sound_events_.push_back({cycle, uint8_t(i), uint8_t(timer),
                                                int8_t(fifo.sample), uint8_t(fifo.size),
                                                consumed == 0, refill_requested});
            }
        }
    }
}
} // namespace retro
