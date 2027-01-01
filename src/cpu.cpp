#include "retrolab/core.hpp"
#include <bit>

namespace retro {
namespace {
constexpr uint32_t N = 1u << 31, Z = 1u << 30, C = 1u << 29, V = 1u << 28, T = 1u << 5;
bool is_test_operation(Op operation) {
    return operation == Op::tst || operation == Op::teq || operation == Op::cmp ||
           operation == Op::cmn;
}
void flag(uint32_t& p, uint32_t mask, bool on) {
    p = on ? p | mask : p & ~mask;
}
void update_negative_and_zero(uint32_t& p, uint32_t val) {
    flag(p, N, val & N);
    flag(p, Z, val == 0);
}
std::runtime_error unsupported(uint32_t raw) {
    return std::runtime_error("Opcode outside implemented CPU subset: " + hex(raw));
}
struct ShiftResult {
    uint32_t value;
    bool carry;
};
ShiftResult shift(uint32_t x, ShiftType type, unsigned amount, bool by_reg, bool carry) {
    if (by_reg && amount == 0)
        return {x, carry};
    if (type == ShiftType::lsl) {
        if (amount == 0)
            return {x, carry};
        if (amount < 32)
            return {x << amount, bool((x >> (32 - amount)) & 1)};
        return {0, amount == 32 && bool(x & 1)};
    }
    if (type == ShiftType::lsr) {
        if (amount == 0)
            amount = 32;
        if (amount < 32)
            return {x >> amount, bool((x >> (amount - 1)) & 1)};
        return {0, amount == 32 && bool(x & N)};
    }
    if (type == ShiftType::asr) {
        if (amount == 0)
            amount = 32;
        bool sign = x & N;
        if (amount >= 32)
            return {sign ? 0xffffffffu : 0u, sign};
        return {(x >> amount) | (sign ? (0xffffffffu << (32 - amount)) : 0u),
                bool((x >> (amount - 1)) & 1)};
    }
    if (amount == 0)
        return {(uint32_t(carry) << 31) | (x >> 1), bool(x & 1)}; // RRX
    auto result = std::rotr(x, int(amount % 32));
    return {result, bool(result & N)};
}
struct Arithmetic {
    uint32_t value;
    bool carry, overflow;
};
Arithmetic add_with_carry(uint32_t a, uint32_t b, bool carry) {
    uint64_t sum = uint64_t(a) + b + unsigned(carry);
    auto result = uint32_t(sum);
    return {result, sum >> 32 != 0, (~(a ^ b) & (a ^ result) & N) != 0};
}
} // namespace
bool Cpu::condition_passed(uint8_t cond) const {
    bool n = state.cpsr & N, z = state.cpsr & Z, c = state.cpsr & C, v = state.cpsr & V;
    switch (cond) {
    case 0:
        return z;
    case 1:
        return !z;
    case 2:
        return c;
    case 3:
        return !c;
    case 4:
        return n;
    case 5:
        return !n;
    case 6:
        return v;
    case 7:
        return !v;
    case 8:
        return c && !z;
    case 9:
        return !c || z;
    case 10:
        return n == v;
    case 11:
        return n != v;
    case 12:
        return !z && n == v;
    case 13:
        return z || n != v;
    case 14:
        return true;
    default:
        return false;
    }
}
uint32_t Cpu::reg(uint8_t i, uint32_t pc) const {
    return i == 15 ? pc + ((state.cpsr & T) ? 4 : 8) : state.r[i];
}
void Cpu::transfer(const Instruction& instruction, uint32_t base, uint32_t offset, uint32_t pc,
                   uint64_t sequence, uint32_t& next_pc) {
    if (instruction.thumb && instruction.rn == 15)
        base &= ~3u;
    auto updated_base = instruction.up ? base + offset : base - offset;
    auto address = instruction.pre ? updated_base : base;
    auto width = instruction.width;
    if (instruction.sign && (address & 1))
        width = 1;
    // Instructions use the requested address for rotation, but the bus is aligned.
    auto aligned_address = address & ~(uint32_t(width) - 1);
    uint32_t loaded_value = 0;
    if (instruction.op != Op::str) {
        loaded_value = bus_.read(aligned_address, width, AccessKind::read, pc, sequence);
        if (instruction.sign)
            loaded_value =
                width == 1 ? uint32_t(int8_t(loaded_value)) : uint32_t(int16_t(loaded_value));
        else
            loaded_value = std::rotr(loaded_value, int((address - aligned_address) * 8));
    }
    if (instruction.op != Op::ldr) {
        auto value_to_store = instruction.op == Op::swp ? state.r[instruction.rm]
                              : instruction.rd == 15    ? pc + 12
                                                        : state.r[instruction.rd];
        bus_.write(aligned_address, width, value_to_store, pc, sequence);
        if(instruction.op==Op::str && instruction.rd!=15 && address==aligned_address)
            bus_.note_cpu_memory(aligned_address,pc,value_to_store,state.cpsr,sequence,instruction.rd,width,false);
    }
    if (instruction.writeback)
        state.r[instruction.rn] = updated_base;
    if (instruction.op != Op::str) {
        if (instruction.rd == 15)
            next_pc = loaded_value & ~3u;
        else
            state.r[instruction.rd] = loaded_value;
        if(instruction.op==Op::ldr && instruction.rd!=15 && address==aligned_address && !instruction.sign)
            bus_.note_cpu_memory(aligned_address,pc,loaded_value,state.cpsr,sequence,instruction.rd,width,true);
        bus_.advance(1);
    }
}

StepResult Cpu::step() {
    bus_.service_dma(state.r[15], state.instructions);
    if (bus_.irq_pending() && !(state.cpsr & 128))
        exception(Exception::irq);
    if (state.bios_wait_mask && state.r[15] == state.bios_wait_pc) {
        constexpr uint32_t irq_flags = iwram_base + 0x7ff8;
        auto flags = bus_.peek(irq_flags, 2);
        if (!(flags & state.bios_wait_mask)) {
            // Idle in bounded chunks. Hardware, DMA and IRQ still progress;
            // the next call can enter the real cartridge interrupt handler.
            bus_.advance(32);
            return {state.r[15], 0, {}, false};
        }
        bus_.write(irq_flags, 2, flags & ~state.bios_wait_mask, state.r[15],
                   state.instructions);
        state.bios_wait_mask = 0;
        if (state.bios_wait_irq_disabled)
            state.cpsr |= 128;
    }
    bool thumb = state.cpsr & T;
    uint8_t instruction_width = thumb ? 2 : 4;
    const auto pc = state.r[15];
    const auto sequence = state.instructions;
    auto opcode = bus_.read(pc, instruction_width, AccessKind::fetch, pc, sequence);
    // A failed ARM condition suppresses even unsupported instruction semantics.
    if (!thumb && (opcode >> 28) != 15 && !condition_passed(opcode >> 28)) {
        Instruction instruction;
        instruction.condition = opcode >> 28;
        try {
            instruction = decode_arm(opcode);
        } catch (const std::runtime_error&) {
        }
        bus_.service_dma(pc, sequence);
        state.r[15] = pc + 4;
        ++state.instructions;
        return {pc, opcode, instruction, false};
    }
    auto instruction = thumb ? decode_thumb(uint16_t(opcode)) : decode_arm(opcode);
    const bool condition_met = condition_passed(instruction.condition);
    uint32_t next_pc = pc + instruction_width;
    if (condition_met) {
        bool carry = state.cpsr & C;
        auto operand_pc = pc + (instruction.register_shift ? 4 : 0);
        auto left_operand = reg(instruction.rn, operand_pc);
        if (thumb && instruction.rn == 15 && instruction.op == Op::add &&
            !instruction.register_operand)
            left_operand &= ~3u;
        if (instruction.register_shift)
            bus_.advance(1);
        ShiftResult shifted_operand{instruction.immediate,
                                    instruction.rotation ? bool(instruction.immediate & N) : carry};
        if (instruction.register_operand)
            shifted_operand = shift(reg(instruction.rm, operand_pc), instruction.shift,
                                    instruction.register_shift ? (state.r[instruction.rs] & 255)
                                                               : instruction.shift_amount,
                                    instruction.register_shift, carry);
        auto right_operand = shifted_operand.value;
        uint32_t result = 0;
        bool arithmetic = false;
        Arithmetic arithmetic_result{};
        if (instruction.op == Op::mul || instruction.op == Op::mla ||
            (instruction.op >= Op::umull && instruction.op <= Op::smlal)) {
            auto multiplier = state.r[instruction.rs];
            bool wide = instruction.op >= Op::umull;
            bool accumulate = instruction.op == Op::mla || instruction.op == Op::umlal ||
                              instruction.op == Op::smlal;
            if (instruction.op != Op::umull && instruction.op != Op::umlal && (multiplier & N))
                multiplier = ~multiplier;
            unsigned multiply_cycles = multiplier < 256        ? 1
                                       : multiplier < 65536    ? 2
                                       : multiplier < 16777216 ? 3
                                                               : 4;
            bus_.advance(multiply_cycles + wide + accumulate);
        }
        switch (instruction.op) {
        case Op::and_:
        case Op::tst:
            result = left_operand & right_operand;
            break;
        case Op::eor:
        case Op::teq:
            result = left_operand ^ right_operand;
            break;
        case Op::orr:
            result = left_operand | right_operand;
            break;
        case Op::bic:
            result = left_operand & ~right_operand;
            break;
        case Op::mov:
            result = right_operand;
            break;
        case Op::mvn:
            result = ~right_operand;
            break;
        case Op::add:
        case Op::cmn:
            arithmetic_result = add_with_carry(left_operand, right_operand, false);
            arithmetic = true;
            break;
        case Op::adc:
            arithmetic_result = add_with_carry(left_operand, right_operand, carry);
            arithmetic = true;
            break;
        case Op::sub:
        case Op::cmp:
            arithmetic_result = add_with_carry(left_operand, ~right_operand, true);
            arithmetic = true;
            break;
        case Op::sbc:
            arithmetic_result = add_with_carry(left_operand, ~right_operand, carry);
            arithmetic = true;
            break;
        case Op::rsb:
            arithmetic_result = add_with_carry(right_operand, ~left_operand, true);
            arithmetic = true;
            break;
        case Op::rsc:
            arithmetic_result = add_with_carry(right_operand, ~left_operand, carry);
            arithmetic = true;
            break;
        case Op::mul:
        case Op::mla:
            result = state.r[instruction.rm] * state.r[instruction.rs] +
                     (instruction.op == Op::mla ? state.r[instruction.rn] : 0u);
            state.r[instruction.rd] = result;
            if (instruction.set_flags)
                update_negative_and_zero(
                    state.cpsr,
                    result); // C architecturally unpredictable; preserve deterministically.
            break;
        case Op::mrs:
            state.r[instruction.rd] = instruction.special ? spsr() : state.cpsr;
            break;
        case Op::msr: {
            uint32_t mask = (instruction.list & 8) ? 0xf0000000 : 0;
            if ((instruction.list & 1) && (state.cpsr & 31) != 16)
                mask |= instruction.special ? 255 : 0xdf;
            if (instruction.special)
                spsr() = (spsr() & ~mask) | (right_operand & mask);
            else
                set_cpsr((state.cpsr & ~mask) | (right_operand & mask));
            break;
        }
        case Op::swi:
        case Op::undef:
            if (instruction.op == Op::swi && !bus_.has_vectors() &&
                bios(instruction.immediate >> (thumb ? 0 : 16)))
                break;
            exception(instruction.op == Op::swi ? Exception::swi : Exception::undefined);
            next_pc = state.r[15];
            break;
        case Op::bl_hi:
            state.r[14] = pc + 4 + right_operand;
            break;
        case Op::bl_lo:
            next_pc = (state.r[14] + right_operand) & ~1u;
            state.r[14] = (pc + 2) | 1;
            break;
        case Op::umull:
        case Op::umlal:
        case Op::smull:
        case Op::smlal: {
            auto x = state.r[instruction.rm], y = state.r[instruction.rs];
            uint64_t wide = (instruction.op == Op::smull || instruction.op == Op::smlal)
                                ? uint64_t(int64_t(int32_t(x)) * int32_t(y))
                                : uint64_t(x) * y;
            if (instruction.op == Op::umlal || instruction.op == Op::smlal)
                wide += (uint64_t(state.r[instruction.rn]) << 32) | state.r[instruction.rd];
            state.r[instruction.rd] = uint32_t(wide);
            state.r[instruction.rn] = uint32_t(wide >> 32);
            if (instruction.set_flags) {
                flag(state.cpsr, N, wide >> 63);
                flag(state.cpsr, Z, !wide);
            }
            break;
        }
        case Op::ldm:
        case Op::stm:
            block(instruction, pc, next_pc);
            break;
        case Op::ldr:
        case Op::str:
        case Op::swp:
            transfer(instruction, left_operand, right_operand, pc, sequence, next_pc);
            break;
        case Op::branch:
            if (instruction.link)
                state.r[14] = pc + 4;
            next_pc = reg(15, pc) + right_operand;
            break;
        case Op::bx: {
            auto target = reg(instruction.rm, pc);
            bool to_thumb = target & 1;
            flag(state.cpsr, T, to_thumb);
            next_pc = target & ~(to_thumb ? 1u : 3u);
            break;
        }
        default:
            throw unsupported(opcode);
        }
        if (instruction.op >= Op::and_ && instruction.op <= Op::mvn) {
            if (arithmetic)
                result = arithmetic_result.value;
            if (!is_test_operation(instruction.op) && instruction.rd == 15) {
                if (instruction.set_flags)
                    set_cpsr(spsr());
                next_pc = result & ~((state.cpsr & T) ? 1u : 3u);
            } else {
                if (!is_test_operation(instruction.op))
                    state.r[instruction.rd] = result;
                if (instruction.set_flags) {
                    update_negative_and_zero(state.cpsr, result);
                    flag(state.cpsr, C,
                         arithmetic ? arithmetic_result.carry : shifted_operand.carry);
                    if (arithmetic)
                        flag(state.cpsr, V, arithmetic_result.overflow);
                }
            }
        }
    }
    bool writes_pc =
        instruction.op == Op::branch || instruction.op == Op::bx || instruction.op == Op::bl_lo ||
        (instruction.op == Op::ldm && (!instruction.list || (instruction.list & 0x8000))) ||
        (instruction.rd == 15 &&
         (instruction.op == Op::ldr || (instruction.op >= Op::and_ && instruction.op <= Op::mvn &&
                                        !is_test_operation(instruction.op))));
    if (condition_met && writes_pc) {
        bus_.break_sequence();
        bus_.advance(2);
    }
    bus_.service_dma(pc, sequence);
    state.r[15] = next_pc;
    ++state.instructions;
    return {pc, opcode, instruction, condition_met};
}
} // namespace retro
