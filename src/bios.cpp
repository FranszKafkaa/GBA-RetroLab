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
            for (unsigned i = 0; i < burst; ++i) {
                data[i] = fill ? fill_value : read(source, width);
                if (!fill)
                    source += width;
            }
            for (unsigned i = 0; i < burst; ++i) {
                write(destination, width, data[i]);
                destination += width;
            }
            bus_.service_dma(registers[15], state.instructions);
        }
        return true;
    }
    return false;
}
} // namespace retro
