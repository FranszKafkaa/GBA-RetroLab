#include "retrolab/core.hpp"
#include <cmath>
#include <numbers>

namespace retro {
bool Cpu::bios(unsigned service) {
    auto& registers = state.r;
    auto read = [&](uint32_t a, unsigned w) {
        return bus_.read(a, w, AccessKind::read, registers[15], state.instructions);
    };
    auto write = [&](uint32_t a, unsigned w, uint32_t value) {
        bus_.write(a, w, value, registers[15], state.instructions);
    };
    // IntrWait and VBlankIntrWait use the BIOS IRQ acknowledgement word.
    // Keep the suspended caller in CpuState so frame stepping and clones work.
    if (service == 4 || service == 5) {
        constexpr uint32_t irq_flags = iwram_base + 0x7ff8;
        const auto mask = uint16_t(service == 5 ? 1 : registers[1] & 0x3fff);
        if (service == 5 || registers[0])
            write(irq_flags, 2, read(irq_flags, 2) & ~mask);
        write(io_base + 0x208, 2, 1);
        state.bios_wait_mask = mask;
        state.bios_wait_pc = registers[15] + ((state.cpsr & 32) ? 2 : 4);
        state.bios_wait_irq_disabled = bool(state.cpsr & 128);
        if (mask)
            state.cpsr &= ~128u;
        return true;
    }
    // Div and DivArm take the same operands in opposite registers.
    if (service == 6 || service == 7) {
        int64_t dividend = int32_t(registers[service == 6 ? 0 : 1]);
        int64_t divisor = int32_t(registers[service == 6 ? 1 : 0]);
        if (!divisor)
            throw std::runtime_error("BIOS Div by zero");
        int64_t quotient = dividend / divisor;
        registers[0] = uint32_t(quotient);
        registers[1] = uint32_t(dividend % divisor);
        registers[3] = uint32_t(quotient < 0 ? -quotient : quotient);
        return true;
    }
    // BgAffineSet and ObjAffineSet share the matrix, but not the layout.
    if (service == 14 || service == 15) {
        bool for_objects = service == 15;
        uint32_t source = registers[0], destination = registers[1],
                 stride = for_objects ? registers[3] : 2;
        if (registers[2] > 65536)
            throw std::runtime_error("Affine series too large");
        for (unsigned i = 0; i < registers[2]; ++i) {
            auto params = source + (for_objects ? 0 : 12);
            int scale_x = int16_t(read(params, 2)), scale_y = int16_t(read(params + 2, 2));
            double angle = (read(params + 4, 2) >> 8) * std::numbers::pi / 128;
            int sine = int(std::sin(angle) * 16384), cosine = int(std::cos(angle) * 16384);
            int matrix[]{(scale_x * cosine) >> 14, -((scale_x * sine) >> 14),
                         (scale_y * sine) >> 14, (scale_y * cosine) >> 14};
            for (int value : matrix) {
                write(destination, 2, value);
                destination += stride;
            }
            if (!for_objects) {
                int x = int16_t(read(source + 8, 2)), y = int16_t(read(source + 10, 2));
                for (unsigned axis = 0; axis < 2; ++axis) {
                    auto value = read(source + 4 * axis, 4) - matrix[axis * 2] * x -
                                 matrix[axis * 2 + 1] * y;
                    write(destination, 4, value);
                    destination += 4;
                }
            }
            source += for_objects ? 8 : 20;
        }
        return true;
    }
    if (service == 1 && registers[0] == 0x20) {
        write(io_base, 2, 128);
        for (unsigned offset = 0x120; offset <= 0x12a; offset += 2)
            write(io_base + offset, 2, 0);
        write(io_base + 0x134, 2, 0x8000);
        return true;
    }
    // LZ77UnCompWram (0x11) and LZ77UnCompVram (0x12).
    // VRAM must receive halfword stores, including overlapping backreferences.
    if (service == 0x11 || service == 0x12) {
        uint32_t source = registers[0], destination = registers[1];
        const auto header = read(source, 4);
        const unsigned length = header >> 8;
        const bool vram = service == 0x12;
        if ((header & 0xff) != 0x10 || (vram && ((destination | length) & 1)))
            throw std::runtime_error("Invalid BIOS LZ77 header or VRAM alignment");
        source += 4;
        std::vector<uint8_t> decoded;
        decoded.reserve(length);
        auto next_byte = [&] { return uint8_t(read(source++, 1)); };
        auto emit = [&](uint8_t byte) {
            decoded.push_back(byte);
            unsigned n = unsigned(decoded.size());
            if (!vram) {
                write(destination + n - 1, 1, byte);
                bus_.note_resource_transfer(registers[0],destination+n-1,1,ResourceTransferKind::lz77,registers[15]);
            } else if (!(n & 1)) {
                write(destination + n - 2, 2, decoded[n - 2] | (unsigned(byte) << 8));
                bus_.note_resource_transfer(registers[0],destination+n-2,2,ResourceTransferKind::lz77,registers[15]);
            }
        };
        while (decoded.size() < length) {
            const unsigned flags = next_byte();
            for (unsigned bit = 0x80; bit && decoded.size() < length; bit >>= 1) {
                if (!(flags & bit)) {
                    emit(next_byte());
                    continue;
                }
                const unsigned first = next_byte(), second = next_byte();
                const unsigned count = (first >> 4) + 3;
                const unsigned distance = ((first & 15) << 8 | second) + 1;
                if (distance > decoded.size())
                    throw std::runtime_error("Invalid BIOS LZ77 backreference");
                for (unsigned i = 0; i < count && decoded.size() < length; ++i)
                    emit(decoded[decoded.size() - distance]);
            }
            bus_.service_dma(registers[15], state.instructions);
        }
        bus_.note_decompression({registers[0],registers[1],length,registers[15],bus_.cycles()});
        return true;
    }
    // CpuFastSet handles eight words at a time; DMA may run after each burst.
    if (service == 11 || service == 12) {
        bool fast = service == 12, fill = registers[2] & (1 << 24);
        unsigned width = fast || (registers[2] & (1 << 26)) ? 4 : 2;
        uint32_t source = registers[0] & ~(width - 1), destination = registers[1] & ~(width - 1);
        unsigned count = registers[2] & 0x1fffff;
        if (!count || source < ewram_base)
            return true;
        if (fast)
            count = (count + 7) & ~7u;
        uint32_t fill_value = fill ? read(source, width) : 0;
        unsigned burst = fast ? 8 : 1;
        for (unsigned n = 0; n < count; n += burst) {
            uint32_t data[8];
            uint32_t first_source=source;
            for (unsigned i = 0; i < burst; ++i) {
                data[i] = fill ? fill_value : read(source, width);
                if (!fill)
                    source += width;
            }
            for (unsigned i = 0; i < burst; ++i) {
                write(destination, width, data[i]);
                // FastSet reads a burst before writing it. Do not claim
                // lineage if aliased source bytes may have been overwritten.
                if((first_source>>24)!=(destination>>24) || (!fast && !fill &&
                   ((source-width)>>24)==(destination>>24) &&
                   ((source-width)&0x7fff)!=(destination&0x7fff)))
                    bus_.note_resource_transfer(first_source+(fill?0:i*width),destination,
                        uint8_t(width),fill?ResourceTransferKind::bios_fill:ResourceTransferKind::bios_copy,registers[15]);
                destination += width;
            }
            bus_.service_dma(registers[15], state.instructions);
        }
        return true;
    }
    return false;
}
} // namespace retro
