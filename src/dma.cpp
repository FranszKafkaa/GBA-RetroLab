#include "retrolab/core.hpp"

namespace retro {
namespace {
constexpr uint16_t enabled = 0x8000;
}

// Pending channels run in numeric priority order.
void Bus::trigger(unsigned timing) {
    for (int i = 0; i < 4; ++i)
        if (!dma_[i].running && (dma_[i].control & 0xb800) == (enabled | (timing << 12)))
            dma_[i].pending = true;
}
void Bus::gamepak_drq() {
    auto& cart = dma_[3];
    if ((cart.control & 0x8800) == 0x8800 && !cart.running)
        cart.pending = true;
}
void Bus::service_dma(uint32_t pc, uint64_t instruction) {
    for (int i = 0; i < 4; ++i)
        if (dma_[i].pending)
            run_dma(i, pc, instruction);
}

void Bus::run_dma(int i, uint32_t pc, uint64_t instruction) {
    auto& channel = dma_[i];
    const auto control_bits = channel.control;
    bool audio = (i == 1 || i == 2) && (control_bits & 0x3000) == 0x3000;
    bool external_request = control_bits & 0x800;
    unsigned width = audio || (control_bits & 0x400) ? 4 : 2;
    unsigned count = audio ? 4 : external_request ? 1 : channel.remaining;
    unsigned source_mode = (control_bits >> 7) & 3,
             destination_mode = audio ? 2 : (control_bits >> 5) & 3;
    auto address_stride = [&](unsigned mode) {
        return mode == 2 ? 0u : mode == 1 ? 0u - width : width;
    };
    if (i == 3 && width == 2 && serial(channel.to))
        eeprom_.begin(count);
    int previous_channel = active_;
    active_ = i;
    channel.running = true;
    channel.pending = false;
    break_sequence();
    advance(2);
    try {
        bool sequential = false;
        for (unsigned n = 0; n < count && (channel.control & enabled); ++n) {
            if (sequential && source_mode == 0) {
                sequential_ = true;
                next_address_ = channel.from;
            }
            auto value = read(channel.from, width, AccessKind::read, pc, instruction);
            write(channel.to, width, value, pc, instruction);
            note_resource_transfer(channel.from,channel.to,uint8_t(width),ResourceTransferKind::dma,pc);
            channel.from += address_stride(source_mode);
            channel.to += address_stride(destination_mode);
            sequential = true;
            // A higher priority channel can take over between complete units.
            for (int j = 0; j < i; ++j)
                if (dma_[j].pending) {
                    run_dma(j, pc, instruction);
                    sequential = false;
                }
        }
    } catch (...) {
        active_ = previous_channel;
        channel.running = false;
        break_sequence();
        throw;
    }
    active_ = previous_channel;
    channel.running = false;
    break_sequence();
    if (!(channel.control & enabled))
        return;
    if (external_request && --channel.remaining)
        return;
    if (control_bits & 0x4000)
        request_irq(0x100u << i);
    if ((control_bits & 0x200) && (control_bits & 0x3800)) {
        if (destination_mode == 3)
            channel.to = channel.dest & ~(width - 1);
        channel.remaining = channel.count ? channel.count : (i == 3 ? 65536 : 16384);
    } else
        channel.control &= ~enabled;
}
} // namespace retro
