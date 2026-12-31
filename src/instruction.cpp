#include "retrolab/core.hpp"
#include <bit>

namespace retro {
namespace {
constexpr Op alu_operations[]{Op::and_, Op::eor, Op::sub, Op::rsb, Op::add, Op::adc,
                              Op::sbc,  Op::rsc, Op::tst, Op::teq, Op::cmp, Op::cmn,
                              Op::orr,  Op::mov, Op::bic, Op::mvn};
bool is_test_operation(Op operation) {
    return operation == Op::tst || operation == Op::teq || operation == Op::cmp ||
           operation == Op::cmn;
}
bool is_unary_operation(Op operation) {
    return operation == Op::mov || operation == Op::mvn;
}
std::runtime_error unsupported(uint32_t raw) {
    return std::runtime_error("Opcode outside implemented CPU subset: " + hex(raw));
}
} // namespace

// Match special encodings before the broad data-processing and transfer masks.
Instruction decode_arm(uint32_t raw) {
    Instruction decoded;
    decoded.condition = uint8_t(raw >> 28);
    if (decoded.condition == 15)
        throw unsupported(raw);
    if ((raw & 0x0ffffff0) == 0x012fff10) {
        decoded.op = Op::bx;
        decoded.rm = raw & 15;
        return decoded;
    }
    if ((raw & 0x0f000000) == 0x0f000000) {
        decoded.op = Op::swi;
        decoded.immediate = raw & 0xffffff;
        return decoded;
    }
    if ((raw & 0x0fbf0fff) == 0x010f0000) {
        decoded.op = Op::mrs;
        decoded.special = raw & (1 << 22);
        decoded.rd = (raw >> 12) & 15;
        if (decoded.rd == 15)
            throw unsupported(raw);
        return decoded;
    }
    if ((raw & 0x0fb0fff0) == 0x0120f000 || (raw & 0x0fb0f000) == 0x0320f000) {
        decoded.op = Op::msr;
        decoded.special = raw & (1 << 22);
        decoded.list = (raw >> 16) & 15;
        decoded.register_operand = !(raw & (1 << 25));
        decoded.rm = raw & 15;
        if (decoded.register_operand && decoded.rm == 15)
            throw unsupported(raw);
        decoded.immediate = std::rotr(raw & 255, int((raw >> 8) & 15) * 2);
        return decoded;
    }
    if ((raw & 0x0e000000) == 0x08000000) {
        decoded.op = (raw & (1 << 20)) ? Op::ldm : Op::stm;
        decoded.pre = raw & (1 << 24);
        decoded.up = raw & (1 << 23);
        decoded.special = raw & (1 << 22);
        decoded.writeback = raw & (1 << 21);
        decoded.rn = (raw >> 16) & 15;
        decoded.list = raw & 65535;
        if (decoded.rn == 15)
            throw unsupported(raw);
        return decoded;
    }
    if ((raw & 0x0f8000f0) == 0x00800090) {
        constexpr Op wide[]{Op::umull, Op::umlal, Op::smull, Op::smlal};
        decoded.op = wide[(raw >> 21) & 3];
        decoded.set_flags = raw & (1 << 20);
        decoded.rn = (raw >> 16) & 15;
        decoded.rd = (raw >> 12) & 15;
        decoded.rs = (raw >> 8) & 15;
        decoded.rm = raw & 15;
        if (decoded.rn == 15 || decoded.rd == 15 || decoded.rs == 15 || decoded.rm == 15 ||
            decoded.rn == decoded.rd || decoded.rn == decoded.rm || decoded.rd == decoded.rm)
            throw unsupported(raw);
        return decoded;
    }
    if ((raw & 0x0fb00ff0) == 0x01000090) {
        decoded.op = Op::swp;
        decoded.width = (raw & (1 << 22)) ? 1 : 4;
        decoded.rn = (raw >> 16) & 15;
        decoded.rd = (raw >> 12) & 15;
        decoded.rm = raw & 15;
        if (decoded.rn == 15 || decoded.rd == 15 || decoded.rm == 15)
            throw unsupported(raw);
        return decoded;
    }
    if ((raw & 0x0fc000f0) == 0x00000090) {
        decoded.op = (raw & (1u << 21)) ? Op::mla : Op::mul;
        decoded.set_flags = raw & (1u << 20);
        decoded.rd = (raw >> 16) & 15;
        decoded.rn = (raw >> 12) & 15;
        decoded.rs = (raw >> 8) & 15;
        decoded.rm = raw & 15;
        // ARM7TDMI forbids PC and Rd == Rm in multiply.
        if (decoded.rd == 15 || decoded.rm == 15 || decoded.rs == 15 || decoded.rd == decoded.rm ||
            (decoded.op == Op::mla ? decoded.rn == 15 : decoded.rn != 0))
            throw unsupported(raw);
        return decoded;
    }
    if ((raw & 0x0e000000) == 0x0a000000) {
        decoded.op = Op::branch;
        decoded.link = raw & (1u << 24);
        auto imm = raw & 0x00ffffff;
        if (imm & 0x00800000)
            imm |= 0xff000000;
        decoded.immediate = imm << 2;
        return decoded;
    }
    if ((raw & 0x0c000000) == 0 && ((raw & (1u << 25)) || (raw & 0x90) != 0x90)) {
        decoded.op = alu_operations[(raw >> 21) & 15];
        decoded.set_flags = raw & (1u << 20);
        decoded.rn = (raw >> 16) & 15;
        decoded.rd = (raw >> 12) & 15;
        if ((is_test_operation(decoded.op) && (!decoded.set_flags || decoded.rd != 0)) ||
            (is_unary_operation(decoded.op) && decoded.rn != 0))
            throw unsupported(raw);
        if (raw & (1u << 25)) {
            decoded.rotation = ((raw >> 8) & 15) * 2;
            decoded.immediate = std::rotr(raw & 0xff, int(decoded.rotation));
        } else {
            decoded.register_operand = true;
            decoded.rm = raw & 15;
            decoded.shift = ShiftType((raw >> 5) & 3);
            decoded.register_shift = raw & 16;
            if (decoded.register_shift) {
                decoded.rs = (raw >> 8) & 15;
                if (decoded.rs == 15)
                    throw unsupported(raw);
            } else
                decoded.shift_amount = (raw >> 7) & 31;
        }
        return decoded;
    }
    bool half = (raw & 0x0e000090) == 0x90 && (raw & 0x60);
    if (half || (raw & 0x0c000000) == 0x04000000) {
        decoded.op = (raw & (1 << 20)) ? Op::ldr : Op::str;
        decoded.pre = raw & (1 << 24);
        decoded.up = raw & (1 << 23);
        decoded.writeback = !decoded.pre || (raw & (1 << 21));
        decoded.rn = (raw >> 16) & 15;
        decoded.rd = (raw >> 12) & 15;
        decoded.rm = raw & 15;
        if (half) {
            decoded.sign = raw & 64;
            decoded.width = (raw & 32) ? 2 : 1;
            decoded.register_operand = !(raw & (1 << 22));
            decoded.immediate = ((raw >> 4) & 0xf0) | (raw & 15);
            if ((decoded.sign && decoded.op == Op::str) ||
                (decoded.register_operand && (raw & 0xf00)))
                throw unsupported(raw);
        } else {
            decoded.width = (raw & (1 << 22)) ? 1 : 4;
            decoded.register_operand = raw & (1 << 25);
            decoded.special = !decoded.pre && (raw & (1 << 21));
            decoded.immediate = raw & 0xfff;
            if (decoded.register_operand) {
                if (raw & 16) {
                    decoded.op = Op::undef;
                    return decoded;
                }
                decoded.shift = ShiftType((raw >> 5) & 3);
                decoded.shift_amount = (raw >> 7) & 31;
            }
        }
        if ((decoded.writeback && decoded.rn == 15) ||
            (decoded.register_operand && decoded.rm == 15) ||
            (decoded.rd == 15 && decoded.width != 4))
            throw unsupported(raw);
        return decoded;
    }
    if ((raw & 0x0c000000) == 0x0c000000) {
        decoded.op = Op::undef;
        return decoded;
    }
    throw unsupported(raw);
}
// Each mask identifies an instruction family in the 16-bit THUMB format.
Instruction decode_thumb(uint16_t raw) {
    Instruction decoded;
    decoded.thumb = true;
    decoded.size = 2;
    decoded.condition = 14;
    if ((raw & 0xf800) == 0x1800) {
        decoded.op = (raw & 0x200) ? Op::sub : Op::add;
        decoded.set_flags = true;
        decoded.rd = raw & 7;
        decoded.rn = (raw >> 3) & 7;
        decoded.register_operand = (raw & 0x400) == 0;
        decoded.rm = (raw >> 6) & 7;
        decoded.immediate = decoded.rm;
        return decoded;
    }
    if ((raw & 0xe000) == 0) {
        decoded.op = Op::mov;
        decoded.set_flags = true;
        decoded.register_operand = true;
        decoded.rd = raw & 7;
        decoded.rm = (raw >> 3) & 7;
        decoded.shift = ShiftType((raw >> 11) & 3);
        decoded.shift_amount = (raw >> 6) & 31;
        return decoded;
    }
    if ((raw & 0xe000) == 0x2000) {
        constexpr Op ops[]{Op::mov, Op::cmp, Op::add, Op::sub};
        decoded.op = ops[(raw >> 11) & 3];
        decoded.rd = decoded.rn = (raw >> 8) & 7;
        decoded.set_flags = true;
        decoded.immediate = raw & 255;
        return decoded;
    }
    if ((raw & 0xfc00) == 0x4000) {
        constexpr Op ops[]{Op::and_, Op::eor, Op::mov, Op::mov, Op::mov, Op::adc, Op::sbc, Op::mov,
                           Op::tst,  Op::rsb, Op::cmp, Op::cmn, Op::orr, Op::mul, Op::bic, Op::mvn};
        unsigned kind = (raw >> 6) & 15;
        decoded.op = ops[kind];
        decoded.rd = decoded.rn = raw & 7;
        decoded.rm = (raw >> 3) & 7;
        decoded.set_flags = true;
        decoded.register_operand = true;
        if (kind == 2 || kind == 3 || kind == 4 || kind == 7) {
            decoded.rs = decoded.rm;
            decoded.rm = decoded.rd;
            decoded.register_shift = true;
            decoded.shift = kind == 7 ? ShiftType::ror : ShiftType(kind - 2);
        } else if (kind == 9) {
            decoded.rn = decoded.rm;
            decoded.register_operand = false;
            decoded.immediate = 0;
        } else if (kind == 13) {
            decoded.rs = decoded.rm;
            decoded.rm = decoded.rd;
        }
        return decoded;
    }
    if ((raw & 0xff87) == 0x4700) {
        decoded.op = Op::bx;
        decoded.rm = (raw >> 3) & 15;
        return decoded;
    }
    if ((raw & 0xfc00) == 0x4400 && (raw & 0x300) != 0x300) {
        constexpr Op high[]{Op::add, Op::cmp, Op::mov};
        decoded.op = high[(raw >> 8) & 3];
        decoded.set_flags = decoded.op == Op::cmp;
        decoded.rd = decoded.rn = (raw & 7) | ((raw >> 4) & 8);
        decoded.rm = (raw >> 3) & 15;
        decoded.register_operand = true;
        return decoded;
    }
    if ((raw & 0xf000) == 0x5000) {
        unsigned kind = (raw >> 9) & 7;
        constexpr uint8_t widths[]{4, 2, 1, 1, 4, 2, 1, 2};
        decoded.op = kind >= 3 ? Op::ldr : Op::str;
        decoded.width = widths[kind];
        decoded.sign = kind == 3 || kind == 7;
        decoded.up = decoded.register_operand = true;
        decoded.rd = raw & 7;
        decoded.rn = (raw >> 3) & 7;
        decoded.rm = (raw >> 6) & 7;
        return decoded;
    }
    if ((raw & 0xf000) == 0xa000) {
        decoded.op = Op::add;
        decoded.rn = (raw & 0x800) ? 13 : 15;
        decoded.rd = (raw >> 8) & 7;
        decoded.immediate = (raw & 255) * 4;
        return decoded;
    }
    if ((raw & 0xff00) == 0xb000) {
        decoded.op = (raw & 128) ? Op::sub : Op::add;
        decoded.rn = decoded.rd = 13;
        decoded.immediate = (raw & 127) * 4;
        return decoded;
    }
    if ((raw & 0xf600) == 0xb400 || (raw & 0xf000) == 0xc000) {
        bool stack = (raw & 0xf000) == 0xb000, load = raw & 0x800;
        decoded.op = load ? Op::ldm : Op::stm;
        decoded.writeback = true;
        decoded.rn = stack ? 13 : ((raw >> 8) & 7);
        decoded.list = raw & 255;
        if (stack && (raw & 256))
            decoded.list |= load ? 0x8000 : 0x4000;
        decoded.pre = stack && !load;
        decoded.up = !decoded.pre;
        return decoded;
    }
    if ((raw & 0xff00) == 0xdf00) {
        decoded.op = Op::swi;
        decoded.immediate = raw & 255;
        return decoded;
    }
    if ((raw & 0xff00) == 0xde00) {
        decoded.op = Op::undef;
        return decoded;
    }
    if ((raw & 0xf000) == 0xf000) {
        decoded.op = (raw & 0x800) ? Op::bl_lo : Op::bl_hi;
        decoded.immediate = raw & 2047;
        if (decoded.op == Op::bl_hi) {
            if (decoded.immediate & 1024)
                decoded.immediate |= 0xfffff800;
            decoded.immediate <<= 12;
        } else
            decoded.immediate <<= 1;
        return decoded;
    }
    if ((raw & 0xf800) == 0x4800 || (raw & 0xf000) == 0x9000) {
        // Literal pool or SP-relative word transfer.
        decoded.rn = (raw & 0x8000) ? 13 : 15;
        decoded.rd = (raw >> 8) & 7;
        decoded.op = (raw & 0x0800) ? Op::ldr : Op::str;
        decoded.up = true;
        decoded.immediate = (raw & 255) * 4;
        return decoded;
    }
    if ((raw & 0xe000) == 0x6000 || (raw & 0xf000) == 0x8000) {
        decoded.op = (raw & 0x0800) ? Op::ldr : Op::str;
        decoded.width = (raw & 0x8000) ? 2 : ((raw & 0x1000) ? 1 : 4);
        decoded.rn = (raw >> 3) & 7;
        decoded.rd = raw & 7;
        decoded.up = true;
        decoded.immediate = ((raw >> 6) & 31) * decoded.width;
        return decoded;
    }
    if ((raw & 0xf000) == 0xd000 && ((raw >> 8) & 15) < 14) {
        decoded.op = Op::branch;
        decoded.condition = (raw >> 8) & 15;
        uint32_t off = raw & 255;
        if (off & 128)
            off |= 0xffffff00;
        decoded.immediate = off << 1;
        return decoded;
    }
    if ((raw & 0xf800) == 0xe000) {
        decoded.op = Op::branch;
        uint32_t off = raw & 0x7ff;
        if (off & 0x400)
            off |= 0xfffff800;
        decoded.immediate = off << 1;
        return decoded;
    }
    decoded.op = Op::undef;
    return decoded;
}
std::string disassemble(const Instruction& decoded) {
    constexpr const char* operation_names[]{
        "UNKNOWN", "AND", "EOR",   "SUB",   "RSB",   "ADD",   "ADC", "SBC",   "RSC",
        "TST",     "TEQ", "CMP",   "CMN",   "ORR",   "MOV",   "BIC", "MVN",   "MUL",
        "MLA",     "LDR", "STR",   "B",     "BX",    "LDM",   "STM", "BL.hi", "BL.lo",
        "MRS",     "MSR", "UMULL", "UMLAL", "SMULL", "SMLAL", "SWP", "SWI",   "UND"};
    constexpr const char* condition_suffixes[]{"EQ", "NE", "CS", "CC", "MI", "PL", "VS", "VC",
                                               "HI", "LS", "GE", "LT", "GT", "LE", "",   ""};
    constexpr const char* shift_names[]{"LSL", "LSR", "ASR", "ROR"};
    auto register_name = [](uint8_t i) { return std::string("R") + std::to_string(i); };
    std::string mnemonic = operation_names[unsigned(decoded.op)];
    if (decoded.op == Op::unknown)
        return mnemonic;
    if (decoded.op == Op::branch && decoded.link)
        mnemonic += "L";
    mnemonic += condition_suffixes[decoded.condition];
    if (decoded.set_flags && !is_test_operation(decoded.op))
        mnemonic += "S";
    if (decoded.op == Op::branch)
        return mnemonic + (decoded.thumb ? " pc+4+" : " pc+8+") + hex(decoded.immediate);
    if (decoded.op == Op::bx)
        return mnemonic + " " + register_name(decoded.rm);
    if (decoded.op == Op::mul || decoded.op == Op::mla)
        return mnemonic + " " + register_name(decoded.rd) + ", " + register_name(decoded.rm) +
               ", " + register_name(decoded.rs) +
               (decoded.op == Op::mla ? ", " + register_name(decoded.rn) : "");
    std::string operand = "#" + hex(decoded.immediate);
    if (decoded.register_operand) {
        operand = register_name(decoded.rm);
        if (decoded.register_shift)
            operand += ", " + std::string(shift_names[unsigned(decoded.shift)]) + " " +
                       register_name(decoded.rs);
        else if (decoded.shift_amount || decoded.shift != ShiftType::lsl) {
            if (decoded.shift == ShiftType::ror && decoded.shift_amount == 0)
                operand += ", RRX";
            else
                operand += ", " + std::string(shift_names[unsigned(decoded.shift)]) + " #" +
                           std::to_string(decoded.shift_amount ? decoded.shift_amount : 32);
        }
    }
    if (decoded.op == Op::ldr || decoded.op == Op::str) {
        if (decoded.sign)
            mnemonic += "S";
        if (decoded.width == 1)
            mnemonic += "B";
        if (decoded.width == 2)
            mnemonic += "H";
        if (decoded.special)
            mnemonic += "T";
        if (!decoded.up)
            operand.insert(decoded.register_operand ? 0 : 1, "-");
        return mnemonic + " " + register_name(decoded.rd) + ", [" + register_name(decoded.rn) +
               (decoded.pre ? ", " : "], ") + operand +
               (decoded.pre ? (decoded.writeback ? "]!" : "]") : "");
    }
    if (decoded.op == Op::stm || decoded.op == Op::ldm) {
        if (decoded.thumb && decoded.rn == 13)
            mnemonic = decoded.op == Op::stm ? "PUSH" : "POP";
        else
            mnemonic += std::string(decoded.up ? "I" : "D") + (decoded.pre ? "B " : "A ") +
                        register_name(decoded.rn) + (decoded.writeback ? "!," : ",");
        mnemonic += " {";
        bool first = true;
        for (unsigned i = 0; i < 16; ++i)
            if (decoded.list & (1u << i)) {
                if (!first)
                    mnemonic += ", ";
                mnemonic += register_name(i);
                first = false;
            }
        return mnemonic + (decoded.special ? "}^" : "}");
    }
    if (decoded.op == Op::mrs)
        return mnemonic + " " + register_name(decoded.rd) + (decoded.special ? ", SPSR" : ", CPSR");
    if (decoded.op == Op::msr) {
        mnemonic += decoded.special ? " SPSR_" : " CPSR_";
        for (unsigned i = 0; i < 4; ++i)
            if (decoded.list & (1u << i))
                mnemonic += "cxsf"[i];
        return mnemonic + ", " + operand;
    }
    if (decoded.op == Op::swp)
        return mnemonic + (decoded.width == 1 ? "B " : " ") + register_name(decoded.rd) + ", " +
               register_name(decoded.rm) + ", [" + register_name(decoded.rn) + "]";
    if (decoded.op >= Op::umull && decoded.op <= Op::smlal)
        return mnemonic + " " + register_name(decoded.rd) + ", " + register_name(decoded.rn) +
               ", " + register_name(decoded.rm) + ", " + register_name(decoded.rs);
    if (decoded.op == Op::swi || decoded.op == Op::bl_hi || decoded.op == Op::bl_lo)
        return mnemonic + " " + operand;
    if (decoded.op == Op::undef)
        return mnemonic;
    if (is_unary_operation(decoded.op))
        return mnemonic + " " + register_name(decoded.rd) + ", " + operand;
    if (is_test_operation(decoded.op))
        return mnemonic + " " + register_name(decoded.rn) + ", " + operand;
    return mnemonic + " " + register_name(decoded.rd) + ", " + register_name(decoded.rn) + ", " +
           operand;
}
} // namespace retro
