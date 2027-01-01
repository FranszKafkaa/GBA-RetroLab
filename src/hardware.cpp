#include "retrolab/core.hpp"
#include <algorithm>
#include <utility>

namespace retro {
namespace {
constexpr unsigned line_cycles = 1232;
constexpr unsigned draw_line_at = 960;
constexpr unsigned blank_start = 1006;
constexpr unsigned lines = 228;
constexpr unsigned divisors[]{1, 64, 256, 1024};
constexpr unsigned first_wait[]{4, 3, 2, 8};
constexpr uint16_t enabled = 0x8000;
} // namespace
void Bus::map_vectors(std::vector<uint8_t> image) {
    if (image.size() > 16384)
        throw std::runtime_error("Vector image exceeds 16 KiB");
    vectors_ = std::move(image);
    vector_latch_ = 0;
}
void Bus::charge(uint32_t address, uint8_t width, bool fetch) {
    unsigned cost = 1;
    bool gamepak = address >= rom_base && address < 0x0e000000;
    if (gamepak) {
        unsigned region = (address - rom_base) >> 25;
        unsigned wait_bits = wait_ >> (2 + 3 * region);
        unsigned second = 1 + ((wait_bits & 4) ? 1 : (2u << region));
        bool sequential = sequential_ && address == next_address_ && (address & 0x1ffff) != 0;
        cost = (sequential ? second : 1 + first_wait[wait_bits & 3]) + (width == 4 ? second : 0);
        if (fetch && address == prefetch_.address && (address & 0x1ffff)) {
            unsigned needed = width / 2;
            unsigned hits = std::min(needed, prefetch_.words);
            prefetch_.words -= hits;
            cost = hits == needed ? 1 : (needed - hits) * second - prefetch_.phase;
            if (hits != needed)
                prefetch_.phase = 0;
        } else
            prefetch_ = {};
        prefetch_.address = 0; // bus is occupied until this access completes
    } else if (address >= 0x0e000000 && address < 0x10000000) {
        cost = 1 + first_wait[wait_ & 3];
        prefetch_ = {};
    } else if ((address >> 24) == 2)
        cost = width == 4 ? 6 : 3;
    if (width == 4 && address >= palette_base && address < oam_base)
        cost = 2;
    sequential_ = true;
    next_address_ = address + width;
    advance(cost);
    if (gamepak && fetch && (wait_ & 0x4000) && ((address + width) & 0x1ffff))
        prefetch_.address = address + width;
}
// Timer arithmetic stays batched, but the optional Direct Sound observer
// receives each overflow with its exact offset inside the clock chunk.
void Bus::tick_timers(unsigned clocks) {
    struct OverflowSchedule {
        unsigned count{};
        uint64_t first{}, period{};
    };
    std::array<OverflowSchedule, 2> sound{};
    unsigned overflows = 0;
    for (unsigned i = 0; i < 4; ++i) {
        auto& timer = timers_[i];
        if (!(timer.control & 128)) {
            overflows = 0;
            continue;
        }
        unsigned ticks = overflows;
        uint64_t first_tick = 0, tick_period = 0;
        if (!(timer.control & 4)) {
            unsigned prescaler = divisors[timer.control & 3];
            first_tick = prescaler - timer.phase;
            tick_period = prescaler;
            timer.phase += clocks;
            ticks = timer.phase / prescaler;
            timer.phase %= prescaler;
        } else if (i == 1) {
            // Timer 1 in cascade mode counts timer 0 overflows instead of
            // prescaled CPU cycles. Its first tick may be mid-chunk.
            first_tick = sound[0].first;
            tick_period = sound[0].period;
        }
        unsigned total = timer.count + ticks;
        overflows = 0;
        if (total >= 65536) {
            unsigned period = 65536 - timer.reload;
            overflows = 1 + (total - 65536) / period;
            total = timer.reload + (total - 65536) % period;
            if (i < sound.size() && sound_master_) {
                const unsigned until_first = 65536 - timer.count;
                sound[i] = {overflows, first_tick + (until_first - 1) * tick_period,
                            period * tick_period};
            }
            if (timer.control & 64)
                request_irq(8u << i);
        }
        timer.count = total;
    }

    if (!direct_sound_capture_ && !pcm_capture_) {
        // The held sample, occupancy and pending DMA request are identical
        // when nobody needs the individual intermediate events.
        for (unsigned i = 0; i < sound.size(); ++i)
            if (sound[i].count)
                clock_fifo(i, sound[i].count, cycles_ + sound[i].first);
        return;
    }
    // Merge FIFO overflows and the native PWM sampling grid in chronological order.
    // At a tie, both timer events precede the output frame (new held sample).
    const uint64_t end_cycle = cycles_ + clocks;
    while (sound[0].count || sound[1].count ||
           (pcm_capture_ && next_pwm_cycle_ <= end_cycle)) {
        const bool have_sound = sound[0].count || sound[1].count;
        unsigned i = !sound[0].count || (sound[1].count && sound[1].first < sound[0].first);
        auto& next = sound[i];
        const uint64_t sound_cycle = cycles_ + next.first;
        if (pcm_capture_ && next_pwm_cycle_ <= end_cycle &&
            (!have_sound || next_pwm_cycle_ < sound_cycle)) {
            clock_pwm(next_pwm_cycle_);
            next_pwm_cycle_ += pwm_period();
            continue;
        }
        clock_fifo(i, 1, sound_cycle);
        --next.count;
        next.first += next.period;
    }
}
// Process clock chunks up to the next raster boundary, in chronological order.
void Bus::advance(uint32_t clocks) {
    if (prefetch_.address && active_ < 0) {
        unsigned region = (prefetch_.address - rom_base) >> 25;
        unsigned period = 1 + ((wait_ & (16u << (3 * region))) ? 1 : (2u << region));
        uint64_t elapsed = uint64_t(prefetch_.phase) + clocks;
        unsigned limit = std::min(8u, (0x20000 - (prefetch_.address & 0x1ffff)) / 2);
        prefetch_.words = std::min<uint64_t>(limit, prefetch_.words + elapsed / period);
        prefetch_.phase = prefetch_.words == limit ? 0 : elapsed % period;
    }
    while (clocks) {
        unsigned line_position = cycles_ % line_cycles;
        unsigned next_edge = line_position < draw_line_at  ? draw_line_at
                             : line_position < blank_start ? blank_start
                                                           : line_cycles;
        unsigned elapsed = std::min(clocks, next_edge - line_position);
        tick_timers(elapsed);
        cycles_ += elapsed;
        clocks -= elapsed;
        if (line_position + elapsed != next_edge)
            continue;
        unsigned line = (cycles_ / line_cycles) % lines;
        if (next_edge == draw_line_at) {
            if (line < 160)
                video_.draw(line, display_);
        } else if (next_edge == blank_start) {
            if (status_ & 16)
                request_irq(2);
            if (line < 160)
                trigger(2);
            auto& capture = dma_[3];
            if ((capture.control & 0xb800) == 0xb000 && !capture.running) {
                if (line >= 2 && line < 162)
                    capture.pending = true;
                if (line == 162) {
                    capture.control &= ~enabled;
                    capture.pending = false;
                }
            }
        } else {
            if (line == 160) {
                video_.front_.swap(video_.back_);
                video_.finish_source_frame();
                video_.sides_.swap(video_.next_sides_);
                ++video_.frames_;
                if (status_ & 8)
                    request_irq(1);
                trigger(1);
            }
            if (line == (status_ >> 8) && (status_ & 32))
                request_irq(4);
        }
    }
}
} // namespace retro
