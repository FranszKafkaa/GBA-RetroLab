#include "retrolab/core.hpp"
#include <bit>
#include <utility>

namespace retro {
namespace {
unsigned register_bank_for_mode(uint32_t psr) {
    switch (psr & 31) {
    case 0x10:
    case 0x1f:
        return 0;
    case 0x11:
        return 1;
    case 0x12:
        return 2;
    case 0x13:
        return 3;
    case 0x17:
        return 4;
    case 0x1b:
        return 5;
    default:
        throw std::runtime_error("Invalid processor mode");
    }
}
} // namespace
// Swapping banked registers makes the new mode visible without losing the old bank.
void Cpu::set_cpsr(uint32_t value) {
    unsigned previous = register_bank_for_mode(state.cpsr),
             next_value = register_bank_for_mode(value);
    if (previous != next_value) {
        if (previous == 1 || next_value == 1)
            for (unsigned i = 0; i < 5; ++i)
                std::swap(state.r[i + 8], state.alternate_high[i]);
        for (unsigned i = 0; i < 2; ++i) {
            state.sp_lr[previous][i] = state.r[i + 13];
            state.r[i + 13] = state.sp_lr[next_value][i];
        }
    }
    state.cpsr = value;
}
uint32_t& Cpu::spsr() {
    unsigned index = register_bank_for_mode(state.cpsr);
    if (!index)
        throw std::runtime_error("No SPSR in User/System mode");
    return state.saved[index];
}
uint32_t& Cpu::user_reg(unsigned i) {
    unsigned index = register_bank_for_mode(state.cpsr);
    if (i >= 13 && i <= 14 && index)
        return state.sp_lr[0][i - 13];
    if (i >= 8 && i <= 12 && index == 1)
        return state.alternate_high[i - 8];
    return state.r[i];
}
void Cpu::exception(Exception cause) {
    unsigned vector = 0, mode = 0, offset = 4;
    auto previous = state.cpsr;
    switch (cause) {
    case Exception::reset:
        mode = 0x13;
        break;
    case Exception::undefined:
        vector = 4;
        mode = 0x1b;
        offset = (previous & 32) ? 2 : 4;
        break;
    case Exception::swi:
        vector = 8;
        mode = 0x13;
        offset = (previous & 32) ? 2 : 4;
        break;
    case Exception::prefetch_abort:
        vector = 12;
        mode = 0x17;
        break;
    case Exception::data_abort:
        vector = 16;
        mode = 0x17;
        offset = 8;
        break;
    case Exception::irq:
        vector = 24;
        mode = 0x12;
        break;
    case Exception::fiq:
        vector = 28;
        mode = 0x11;
        break;
    }
    set_cpsr((previous & ~63u) | mode | 128 |
             ((cause == Exception::fiq || cause == Exception::reset) ? 64 : 0));
    spsr() = previous;
    state.r[14] = state.r[15] + offset;
    state.r[15] = vector;
    bus_.break_sequence();
    bus_.advance(2);
}
void Cpu::block(const Instruction& instruction, uint32_t pc, uint32_t& next_pc) {
    bool load = instruction.op == Op::ldm;
    unsigned count = std::popcount(instruction.list);
    // ARM7 empty list transfers PC but advances the base by 16 words.
    unsigned list = count ? instruction.list : 0x8000;
    unsigned byte_count = count ? count * 4 : 64;
    auto base = state.r[instruction.rn],
         end = instruction.up ? base + byte_count : base - byte_count;
    auto address =
        ((instruction.up ? base : end) + (instruction.pre == instruction.up ? 4 : 0)) & ~3u;
    bool use_user_bank = instruction.special && !(load && (list & 0x8000));
    bool writeback = instruction.writeback && !(load && (list & (1u << instruction.rn)));
    bool restore = false;
    for (unsigned i = 0; i < 16; ++i) {
        if (!(list & (1u << i)))
            continue;
        auto& reg = use_user_bank ? user_reg(i) : state.r[i];
        if (load) {
            auto value = bus_.read(address, 4, AccessKind::read, pc, state.instructions);
            if (i == 15) {
                restore = instruction.special;
                next_pc = value;
            } else
                reg = value;
        } else {
            auto value = i == 15 ? pc + (instruction.thumb ? 4 : 12) : reg;
            if (writeback && i == instruction.rn && (list & ((1u << i) - 1)))
                value = end;
            bus_.write(address, 4, value, pc, state.instructions);
        }
        address += 4;
    }
    if (writeback)
        state.r[instruction.rn] = end;
    if (restore)
        set_cpsr(spsr());
    if (load && (list & 0x8000))
        next_pc &= ~((state.cpsr & 32) ? 1u : 3u);
    if (load)
        bus_.advance(1);
}
} // namespace retro
