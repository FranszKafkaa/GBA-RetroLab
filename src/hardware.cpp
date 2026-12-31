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
void Bus::tick_timers(unsigned clocks) {
    unsigned overflows = 0;
    for (unsigned i = 0; i < 4; ++i) {
        auto& timer = timers_[i];
        if (!(timer.control & 128)) {
            overflows = 0;
            continue;
        }
        unsigned ticks = overflows;
        if (!(timer.control & 4)) {
            unsigned prescaler = divisors[timer.control & 3];
            timer.phase += clocks;
            ticks = timer.phase / prescaler;
            timer.phase %= prescaler;
        }
        unsigned total = timer.count + ticks;
        overflows = 0;
        if (total >= 65536) {
            unsigned period = 65536 - timer.reload;
            overflows = 1 + (total - 65536) / period;
            total = timer.reload + (total - 65536) % period;
            if (i < 2 && sound_master_)
                clock_fifo(i, overflows);
            if (timer.control & 64)
                request_irq(8u << i);
        }
        timer.count = total;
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
void Bus::clock_fifo(unsigned timer, unsigned overflows) {
    for (unsigned i = 0; i < 2; ++i) {
        if (((sound_control_ >> (10 + 4 * i)) & 1) != timer)
            continue;
        auto& fifo = fifo_[i];
        unsigned consumed = std::min(overflows, fifo.size);
        if (consumed) {
            fifo.head = (fifo.head + consumed) % 32;
            fifo.sample = fifo.bytes[(fifo.head + 31) % 32];
            fifo.size -= consumed;
        }
        if (fifo.size > 16)
            continue;
        for (int n : {1, 2}) {
            auto& channel = dma_[n];
            if (!channel.running && (channel.control & 0xb000) == 0xb000 &&
                channel.to == io_base + 0xa0 + 4 * i)
                channel.pending = true;
        }
    }
}
} // namespace retro
