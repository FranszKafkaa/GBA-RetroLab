#include "retrolab/core.hpp"
#include <algorithm>
#include <cmath>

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
    // Start a fresh capture window on the global PWM grid.
    previous_pwm_cycle_ = cycles_;
    pwm_sum_left_ = pwm_sum_right_ = 0;
    pwm_weight_ = 0;
    schedule_pwm();
}
void Bus::schedule_pwm() {
    unsigned period = pwm_period();
    next_pwm_cycle_ = cycles_ + period - cycles_ % period;
}
void Bus::clear_pcm_frames() {
    pcm_frames_.clear();
    dropped_pcm_frames_ = 0;
}
void Bus::clock_pwm(uint64_t cycle) {
    int left = 0, right = 0;
    if (sound_master_) {
        for (unsigned i = 0; i < fifo_.size(); ++i) {
            const int gain = (sound_control_ & (1u << (2 + i))) ? 2 : 1;
            const int sample = int8_t(fifo_[i].sample) * gain;
            if (sound_control_ & (1u << (8 + 4 * i)))
                right += sample;
            if (sound_control_ & (1u << (9 + 4 * i)))
                left += sample;
        }
    }
    // Ten-bit biased DAC, with 9/8/7/6 effective PWM amplitude bits.
    // Remove the stationary bias in the exported AC audio approximation.
    const int bias = sound_bias() & 0x3fe;
    const int quantization = 1 << (1 + (sound_bias() >> 14));
    auto dac = [&](int value) {
        int level = std::clamp(bias + value, 0, 1023);
        return ((level & -quantization) - (bias & -quantization)) * 64;
    };
    // Preserve a stable 32768 Hz interface while combining every native
    // PWM update. Time weighting also handles a mid-window mode change.
    const unsigned weight = unsigned(cycle - previous_pwm_cycle_);
    previous_pwm_cycle_ = cycle;
    pwm_sum_left_ += dac(left) * int(weight);
    pwm_sum_right_ += dac(right) * int(weight);
    pwm_weight_ += weight;
    if (cycle % PcmFrame::cycles_per_frame != 0)
        return;
    if (pcm_frames_.size() == PcmFrame::capture_limit)
        ++dropped_pcm_frames_;
    else {
        auto pcm = [&](int sum) {
            return int16_t(std::clamp(sum / int(pwm_weight_), -32768, 32767));
        };
        pcm_frames_.push_back({pcm(pwm_sum_left_), pcm(pwm_sum_right_)});
    }
    pwm_sum_left_ = pwm_sum_right_ = 0;
    pwm_weight_ = 0;
}

// Playback-only reconstruction: a 20 Hz DC blocker followed by a
// second-order Butterworth low-pass at 10 kHz (32768 Hz sampling).
// The constants come from a bilinear transform with frequency prewarping;
// no game or emulator-specific coefficients. Keep filter state per side.
int16_t PlaybackFilter::Channel::process(int16_t input) {
    constexpr double dc_feedback = 0.9961723920675813;
    constexpr double b0 = 0.4023261652800707;
    constexpr double b1 = 0.8046523305601414;
    constexpr double b2 = b0;
    constexpr double a1 = 0.40813103299578596;
    constexpr double a2 = 0.2011736281244968;
    double highpass = input - previous_input + dc_feedback * previous_highpass;
    previous_input = input;
    previous_highpass = highpass;
    double output = b0 * highpass + z1;
    z1 = b1 * highpass - a1 * output + z2;
    z2 = b2 * highpass - a2 * output;
    return int16_t(std::clamp(std::lround(output), -32768L, 32767L));
}
PcmFrame PlaybackFilter::process(PcmFrame input) {
    return {left_.process(input.left), right_.process(input.right)};
}
void PlaybackFilter::reset() {
    left_ = {};
    right_ = {};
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
