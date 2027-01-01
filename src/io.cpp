#include "retrolab/core.hpp"

namespace retro {
namespace {
constexpr unsigned blank_start = 1006;
constexpr unsigned line_cycles = 1232;
constexpr unsigned lines = 228;
constexpr uint16_t enabled = 0x8000;
} // namespace

void Bus::set_keys(uint16_t pressed) {
    keys_ = pressed & 1023;
    unsigned selected = key_control_ & 1023;
    unsigned held = keys_ & selected;
    if ((key_control_ & 0x4000) && selected &&
        ((key_control_ & 0x8000) ? held == selected : held != 0))
        request_irq(1 << 12);
}

// MMIO reads distinguish synthesized video flags from stored registers.
uint16_t Bus::read_io(uint32_t offset) const {
    if (offset >= 8 && offset <= 0x56)
        return video_.reg(offset);
    if (offset == 0x130)
        return keys_ ^ 1023;
    if (offset == 0x132)
        return key_control_;
    if (offset >= 0x120 && offset < 0x150)
        return link_regs_[(offset - 0x120) / 2];
    if (offset >= 0x100 && offset < 0x110) {
        const auto& timer = timers_[(offset - 0x100) / 4];
        return offset & 2 ? timer.control : timer.count;
    }
    if (offset >= 0xb0 && offset < 0xe0) {
        const auto& channel = dma_[(offset - 0xb0) / 12];
        return (offset - 0xb0) % 12 == 10 ? channel.control : 0;
    }
    auto line = (cycles_ / line_cycles) % lines;
    switch (offset) {
    case 0:
        return display_;
    case 2:
        return 0;
    case 4:
        return status_ | (line >= 160 && line < 227) |
               ((cycles_ % line_cycles >= blank_start) << 1) | ((line == (status_ >> 8)) << 2);
    case 6:
        return line;
    case 0x82:
        return sound_control_;
    case 0x84:
        return sound_master_ | psg_.active_mask(cycles_);
    case 0x86:
    case 0xa0:
    case 0xa2:
    case 0xa4:
    case 0xa6:
        return 0;
    case 0x200:
        return ie_;
    case 0x202:
        return flags_;
    case 0x204:
        return wait_;
    case 0x206:
    case 0x20a:
        return 0;
    case 0x208:
        return ime_;
    default:
        if ((offset >= 0x60 && offset <= 0x80) || (offset >= 0x90 && offset < 0xa0))
            return psg_.read(offset,cycles_);
        if (offset >= 0x60 && offset < 0xa0)
            return sound_regs_[(offset - 0x60) / 2];
        throw std::runtime_error("Unsupported MMIO read " + hex(io_base + offset));
    }
}

// Byte stores arrive as masked writes, preserving the other byte.
void Bus::write_io(uint32_t offset, uint16_t value, uint16_t mask) {
    auto merge_bytes = [&](uint16_t old) { return uint16_t((old & ~mask) | (value & mask)); };
    if (offset >= 8 && offset <= 0x56) {
        video_.set_reg(offset, merge_bytes(video_.reg(offset)));
        return;
    }
    if (offset == 0x130)
        return;
    if (offset == 0x132) {
        key_control_ = merge_bytes(key_control_) & 0xc3ff;
        set_keys(keys_);
        return;
    }
    if (offset >= 0x120 && offset < 0x150) {
        auto& reg = link_regs_[(offset - 0x120) / 2];
        reg = merge_bytes(reg);
        return;
    }
    if (offset >= 0x100 && offset < 0x110) {
        auto& timer = timers_[(offset - 0x100) / 4];
        if (!(offset & 2)) {
            timer.reload = merge_bytes(timer.reload);
            return;
        }
        auto control = merge_bytes(timer.control) & (offset == 0x102 ? 0xc3 : 0xc7);
        if ((control & 128) && !(timer.control & 128))
            timer.count = timer.reload;
        if ((control ^ timer.control) & 0x87)
            timer.phase = 0;
        timer.control = control;
        return;
    }
    if (offset >= 0xb0 && offset < 0xe0) {
        auto index = (offset - 0xb0) / 12;
        auto& channel = dma_[index];
        auto register_byte = (offset - 0xb0) % 12;
        if (register_byte < 8) {
            auto& address = register_byte < 4 ? channel.source : channel.dest;
            unsigned shift = (register_byte & 2) * 8;
            address = (address & ~(uint32_t(mask) << shift)) | (uint32_t(value & mask) << shift);
            address &= (register_byte < 4 ? index != 0 : index == 3) ? 0xfffffff : 0x7ffffff;
        } else if (register_byte == 8)
            channel.count = merge_bytes(channel.count) & (index == 3 ? 0xffff : 0x3fff);
        else {
            uint16_t control_bits = merge_bytes(channel.control) & (index == 3 ? 0xffe0 : 0xf7e0);
            if ((control_bits & enabled) && !(channel.control & enabled)) {
                bool special = (control_bits & 0x3000) == 0x3000;
                bool audio = special && (index == 1 || index == 2);
                if ((special && index == 0) || (control_bits & 0x180) == 0x180 ||
                    (audio && channel.dest != io_base + 0xa0 && channel.dest != io_base + 0xa4))
                    throw std::runtime_error("Unsupported special DMA mode");
                unsigned align = (audio || (control_bits & 0x400)) ? 3 : 1;
                channel.from = channel.source & ~align;
                channel.to = channel.dest & ~align;
                channel.remaining = channel.count ? channel.count : (index == 3 ? 65536 : 16384);
                channel.pending = !(control_bits & 0x3800);
            }
            if (!(control_bits & enabled))
                channel.pending = false;
            channel.control = control_bits;
        }
        return;
    }
    switch (offset) {
    case 0:
        display_ = merge_bytes(display_);
        video_.set_reg(0, display_);
        break;
    case 2:
    case 6:
    case 0x206:
    case 0x20a:
        break;
    case 4: {
        bool matched = read_io(4) & 4;
        status_ = merge_bytes(status_) & 0xff38;
        if (!matched && (read_io(4) & 4) && (status_ & 32))
            request_irq(4);
        break;
    }
    case 0x86:
        break;
    case 0x82:
        if (value & mask & 0x0800)
            fifo_[0] = {};
        if (value & mask & 0x8000)
            fifo_[1] = {};
        sound_control_ = merge_bytes(sound_control_) & 0x770f;
        break;
    case 0x84:
        sound_master_ = merge_bytes(sound_master_) & 128;
        psg_.master(sound_master_!=0,cycles_);
        break;
    case 0x88: {
        auto old_period = pwm_period();
        sound_regs_[(0x88 - 0x60) / 2] = merge_bytes(sound_bias()) & 0xc3fe;
        if (pcm_capture_ && pwm_period() != old_period)
            schedule_pwm();
        break;
    }
    case 0xa0:
    case 0xa2:
    case 0xa4:
    case 0xa6: {
        auto& fifo = fifo_[(offset - 0xa0) / 4];
        for (unsigned shift : {0u, 8u}) {
            if ((mask & (255 << shift)) && fifo.size < 32) {
                fifo.bytes[(fifo.head + fifo.size) % 32] = uint8_t(value >> shift);
                ++fifo.size;
            }
        }
        break;
    }
    case 0x200:
        ie_ = merge_bytes(ie_) & 0x3fff;
        break;
    case 0x202:
        flags_ &= ~(value & mask);
        break;
    case 0x204:
        prefetch_ = {};
        wait_ = merge_bytes(wait_) & 0x5fff;
        break;
    case 0x208:
        ime_ = merge_bytes(ime_) & 1;
        break;
    default:
        if ((offset >= 0x60 && offset <= 0x80) || (offset >= 0x90 && offset < 0xa0)) {
            psg_.write(offset,value,mask,cycles_);
            break;
        }
        if (offset >= 0x60 && offset < 0xa0) {
            auto& reg = sound_regs_[(offset - 0x60) / 2];
            reg = merge_bytes(reg);
            break;
        }
        throw std::runtime_error("Unsupported MMIO write " + hex(io_base + offset));
    }
}
} // namespace retro
