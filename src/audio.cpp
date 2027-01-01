#include "retrolab/core.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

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
    // Mix legacy PSG on the same native PWM grid as both FIFOs.
    auto psg=psg_.mix(cycle,sound_control_&3);
    left+=psg[0];right+=psg[1];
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

unsigned Bus::direct_sound_rate() const {
    if (!sound_master_)
        return 0;
    constexpr unsigned divisors[]{1, 64, 256, 1024};
    auto timer_period = [&](unsigned i) -> uint64_t {
        if (!(timers_[i].control & 128))
            return 0;
        return uint64_t(65536 - timers_[i].reload) * divisors[timers_[i].control & 3];
    };
    unsigned rate = 0;
    for (unsigned i = 0; i < fifo_.size(); ++i) {
        if (!(sound_control_ & (0x300u << (4 * i))))
            continue;
        unsigned timer = (sound_control_ >> (10 + 4 * i)) & 1;
        uint64_t period = timer_period(timer);
        if (timer == 1 && (timers_[1].control & 4))
            period = period ? timer_period(0) * (65536 - timers_[1].reload) : 0;
        if (period)
            rate = std::max(rate, unsigned((16777216ull + period / 2) / period));
    }
    return rate;
}

// A fourth-order Butterworth anti-imaging filter, before host conversion.
// The cutoff follows the highest routed FIFO rate so a lower-rate source
// does not remove legitimate content from a second, faster source.
void SourceFilter::set_source_rate(unsigned rate) {
    if (rate == rate_)
        return;
    rate_ = rate;
    active_ = rate && rate * 0.55 < 10000.0;
    left_ = {};
    right_ = {};
    fade_ = 0;
    if (!active_)
        return;
    double cutoff = std::max(500.0, rate * 0.55);
    double k = std::tan(std::numbers::pi * cutoff / PcmFrame::sample_rate);
    // Pole pairs of a fourth-order Butterworth response; low Q first.
    constexpr std::array<double, 2> q{0.541196100146197, 1.306562964876377};
    for (unsigned i = 0; i < sections_.size(); ++i) {
        double norm = 1 / (1 + k / q[i] + k * k);
        double b = k * k * norm;
        sections_[i] = {b, 2 * b, b, 2 * (k * k - 1) * norm,
                        (1 - k / q[i] + k * k) * norm};
    }
}
double SourceFilter::Channel::process(double input, const std::array<Coefficients, 2>& sections) {
    for (unsigned i = 0; i < sections.size(); ++i) {
        const auto& c = sections[i];
        double output = c.b0 * input + z1[i];
        z1[i] = c.b1 * input - c.a1 * output + z2[i];
        z2[i] = c.b2 * input - c.a2 * output;
        input = output;
    }
    return input;
}
PcmFrame SourceFilter::process(PcmFrame input) {
    if (!active_)
        return input;
    // Smoothly introduce a changed filter in a few milliseconds.
    constexpr unsigned transition = 128;
    double blend = double(fade_) / transition;
    if (fade_ < transition)
        ++fade_;
    auto convert = [&](int16_t sample, Channel& channel) {
        double out = channel.process(sample, sections_);
        return int16_t(std::clamp(std::lround(sample + blend * (out - sample)), -32768L, 32767L));
    };
    return {convert(input.left, left_), convert(input.right, right_)};
}
void SourceFilter::reset() {
    rate_ = fade_ = 0;
    active_ = false;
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
