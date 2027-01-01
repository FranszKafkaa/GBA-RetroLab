#include "retrolab/core.hpp"
#include <iostream>
using namespace retro;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x))                                                                                  \
            throw std::runtime_error("Failed: " #x);                                               \
    } while (false)
struct Recorder : TraceSink {
    std::vector<AccessEvent> events;
    void on_access(const AccessEvent& e) override {
        events.push_back(e);
    }
};
std::vector<uint8_t> words(std::initializer_list<uint32_t> ws) {
    std::vector<uint8_t> r;
    for (auto w : ws)
        for (unsigned i = 0; i < 4; ++i)
            r.push_back(uint8_t(w >> (i * 8)));
    return r;
}
template <class F> void throws(F f) {
    bool yes = false;
    try {
        f();
    } catch (const std::runtime_error&) {
        yes = true;
    }
    CHECK(yes);
}
void demo_test() {
    Recorder t;
    Bus b(demo_rom(), &t);
    Cpu c(b);
    for (int i = 0; i < 9; ++i)
        c.step();
    CHECK(c.state.r[3] == 30);
    CHECK(c.state.r[4] == 1);
    CHECK(c.state.r[15] == rom_base + 36);
    CHECK(c.state.instructions == 9);
    CHECK(b.peek(ewram_base, 4) == 0x12345678);
    CHECK(t.events.size() == 11);
    CHECK(t.events[3].kind == AccessKind::read);
    CHECK(t.events[3].address == rom_base + 0x30);
    CHECK(t.events[3].pc == rom_base + 8);
    CHECK(t.events[5].kind == AccessKind::write);
    CHECK(t.events[5].address == ewram_base);
    CHECK(t.events[5].value == 0x12345678);
    auto n = t.events.size();
    CHECK(b.peek(ewram_base, 1) == 0x78);
    CHECK(t.events.size() == n);
}
void arithmetic_test() {
    Bus b(words({0xe2901001, 0xe2512001, 0xe3b03000, 0xe3b04102}));
    Cpu c(b);
    c.state.r[0] = 0x7fffffff;
    c.step();
    CHECK(c.state.r[1] == 0x80000000);
    CHECK((c.state.cpsr & 0xf0000000) == 0x90000000);
    c.step();
    CHECK(c.state.r[2] == 0x7fffffff);
    CHECK((c.state.cpsr & 0xf0000000) == 0x30000000);
    c.step();
    CHECK((c.state.cpsr & 0xf0000000) == 0x70000000); // MOVS #0 preserves C and V
    c.step();
    CHECK(c.state.r[4] == 0x80000000);
    CHECK((c.state.cpsr & 0xf0000000) == 0xb0000000);
    Bus b2(words({0xe2901001, 0xe2512001}));
    Cpu c2(b2);
    c2.state.r[0] = 0xffffffff;
    c2.step();
    CHECK(c2.state.r[1] == 0);
    CHECK((c2.state.cpsr & 0xf0000000) == 0x60000000);
    c2.step();
    CHECK(c2.state.r[2] == 0xffffffff);
    CHECK((c2.state.cpsr & 0xf0000000) == 0x80000000);
}
void branch_test() {
    Bus b(words({0xeb000000, 0xe3a00001, 0xeafffffe}));
    Cpu c(b);
    c.step();
    CHECK(c.state.r[14] == rom_base + 4);
    CHECK(c.state.r[15] == rom_base + 8);
    c.step();
    CHECK(c.state.r[15] == rom_base + 8);
}
void bus_test() {
    Recorder t;
    Bus b(words({0x12345678}), &t);
    CHECK(b.peek(rom_base, 4) == 0x12345678);
    CHECK(b.peek(rom_base + 1, 1) == 0x56);
    CHECK(t.events.empty());
    b.write(iwram_base, 4, 0xabcd1234, 0, 0);
    CHECK(b.peek(iwram_base, 2) == 0x1234);
    b.write(iwram_base + 1, 1, 0xffee, 0, 0);
    CHECK(b.peek(iwram_base, 4) == 0xabcdee34);
    CHECK(t.events.back().value == 0xee);
    throws([&] { (void)b.peek(rom_base + 1, 4); });
    throws([&] { b.write(rom_base, 1, 1, 0, 0); });
    throws([&] { (void)b.peek(0x040003fc, 4); });
    CHECK(decode_arm(0xef000000).op == Op::swi);
}
void open_bus_test() {
    // ARM data read uses the prefetched word, not an emulator exception.
    Bus arm(words({0xe5901000, 0xe1a00000, 0x12345678}));
    Cpu a(arm);
    a.state.r[0] = 0x10000000;
    a.step();
    CHECK(a.state.r[1] == 0x12345678);
    // THUMB on a 16-bit ROM bus mirrors the halfword at PC+4.
    // LDRB R1,[R0], followed by a synthetic prefetch value.
    Recorder trace;
    Bus thumb(words({0x46c07801, 0x46c0abcd}), &trace);
    Cpu t(thumb);
    t.set_cpsr(0x3f);
    t.state.r[0] = 0xe0000001;
    t.step();
    CHECK(t.state.r[1] == 0xab);
    CHECK(trace.events.back().address == 0xe0000001 && trace.events.back().value == 0xab);
    CHECK(thumb.read(0x00004000, 4, AccessKind::read, rom_base, 1) == 0xabcdabcd);
    CHECK(thumb.read(0x10000002, 2, AccessKind::read, rom_base, 1) == 0xabcd);
    thumb.write(0xe0000040, 1, 0x55, rom_base, 1);
    CHECK(thumb.peek(ewram_base, 1) == 0);
    // Debugger reads and impossible instruction fetches remain strict.
    throws([&] { (void)thumb.peek(0xe0000040, 1); });
    throws([&] { (void)thumb.read(0xe0000040, 2, AccessKind::fetch, 0xe0000040, 1); });
}
void transfer_test() {
    Bus b(words({0xe59f0008, 0xe5c10001, 0xe5d12001, 0xe5113000, 0x12345678}));
    Cpu c(b);
    c.state.r[1] = ewram_base;
    c.step();
    CHECK(c.state.r[0] == 0x12345678);
    c.step();
    c.step();
    CHECK(c.state.r[2] == 0x78);
    c.step();
    CHECK(c.state.r[3] == 0x7800);
}
void header_test() {
    std::vector<uint8_t> b(192);
    b[0xa0] = 'A';
    b[0xb2] = 0x96;
    b[0xbd] = uint8_t(0 - 0x41 - 0x96 - 0x19);
    auto h = inspect_header(b);
    CHECK(h.title == "A");
    CHECK(h.checksum == h.expected_checksum);
    CHECK(h.fixed_byte == 0x96);
    throws([&] { inspect_header(std::span<const uint8_t>(b).first(10)); });
}
void conditional_test() {
    Recorder t;
    Bus b(words({0x0f000000, 0xe3a00001, 0xef000000}), &t);
    Cpu c(b);
    auto skipped = c.step();
    CHECK(!skipped.executed);
    CHECK(c.state.instructions == 1);
    CHECK(c.state.r[15] == rom_base + 4);
    CHECK(t.events.size() == 1);
    c.step();
    CHECK(c.state.r[0] == 1);
    c.step();
    CHECK(c.state.instructions == 3);
    CHECK(c.state.r[15] == 8);
    CHECK(c.state.r[14] == rom_base + 12);
}
void shift_test() {
    // MOVS R1,R0,<shift> R2. Test every boundary and carry.
    for (unsigned kind = 0; kind < 4; ++kind)
        for (unsigned amt : {0u, 1u, 31u, 32u, 33u, 64u, 255u, 256u})
            for (uint32_t x : {0u, 1u, 0x80000001u, 0xffffffffu, 0x12345678u})
                for (bool old : {false, true}) {
                    auto opcode = 0xe1b01210u | (kind << 5);
                    Bus b(words({opcode}));
                    Cpu c(b);
                    c.state.r[0] = x;
                    c.state.r[2] = amt;
                    c.state.cpsr |= 0x10000000u | (old ? 0x20000000u : 0u);
                    c.step();
                    uint32_t expected = x;
                    bool carry = old;
                    // Independent bit-at-a-time oracle; register shifts use bottom byte.
                    for (unsigned j = 0; j < (amt & 255); ++j) {
                        if (kind == 0) {
                            carry = expected >> 31;
                            expected <<= 1;
                        } else if (kind == 1) {
                            carry = expected & 1;
                            expected >>= 1;
                        } else if (kind == 2) {
                            carry = expected & 1;
                            expected = (expected >> 1) | (expected & 0x80000000u);
                        } else {
                            carry = expected & 1;
                            expected = (expected >> 1) | (uint32_t(carry) << 31);
                        }
                    }
                    CHECK(c.state.r[1] == expected);
                    CHECK(bool(c.state.cpsr & 0x20000000u) == carry);
                    CHECK(bool(c.state.cpsr & 0x80000000u) == bool(expected >> 31));
                    CHECK(bool(c.state.cpsr & 0x40000000u) == (expected == 0));
                    CHECK(c.state.cpsr & 0x10000000u);
                }
    Bus b(words({0xe1b01060, 0xe1b02020, 0xe1b03040}));
    Cpu c(b);
    c.state.r[0] = 0x80000001u;
    c.state.cpsr |= 0x20000000;
    c.step();
    CHECK(c.state.r[1] == 0xc0000000);
    CHECK(c.state.cpsr & 0x20000000);
    c.step();
    CHECK(c.state.r[2] == 0);
    CHECK(c.state.cpsr & 0x20000000);
    c.step();
    CHECK(c.state.r[3] == 0xffffffff);
    CHECK(c.state.cpsr & 0x20000000);
}
void alu_test() {
    constexpr uint32_t vals[]{0, 1, 0x7fffffff, 0x80000000, 0xffffffff, 0x12345678};
    for (unsigned op = 0; op < 16; ++op)
        for (uint32_t a : vals)
            for (uint32_t b : vals)
                for (bool carry : {false, true}) {
                    bool test = op >= 8 && op <= 11, unary = op == 13 || op == 15;
                    uint32_t raw = 0xe0100000u | (op << 21) | ((unary ? 0u : 1u) << 16) |
                                   ((test ? 0u : 3u) << 12) | 2u;
                    Bus bus(words({raw}));
                    Cpu cpu(bus);
                    cpu.state.r[0] = 0xabcdef;
                    cpu.state.r[1] = a;
                    cpu.state.r[2] = b;
                    cpu.state.r[3] = 0xabcdef;
                    cpu.state.cpsr |= (carry ? 0x20000000u : 0u) | 0x10000000u;
                    cpu.step();
                    uint32_t expected = 0;
                    bool c = carry, v = true, arith = false;
                    int64_t sa = int64_t(a) - (a >> 31 ? 0x100000000ll : 0),
                            sb = int64_t(b) - (b >> 31 ? 0x100000000ll : 0);
                    int64_t signed_result = 0;
                    uint64_t unsigned_result = 0;
                    switch (op) {
                    case 0:
                    case 8:
                        expected = a & b;
                        break;
                    case 1:
                    case 9:
                        expected = a ^ b;
                        break;
                    case 2:
                    case 10:
                        expected = a - b;
                        c = a >= b;
                        signed_result = sa - sb;
                        arith = true;
                        break;
                    case 3:
                        expected = b - a;
                        c = b >= a;
                        signed_result = sb - sa;
                        arith = true;
                        break;
                    case 4:
                    case 11:
                    case 5:
                        unsigned_result = uint64_t(a) + b + (op == 5 && carry);
                        expected = uint32_t(unsigned_result);
                        c = unsigned_result > 0xffffffffu;
                        signed_result = sa + sb + (op == 5 && carry);
                        arith = true;
                        break;
                    case 6:
                        expected = a - b - !carry;
                        c = uint64_t(a) >= uint64_t(b) + !carry;
                        signed_result = sa - sb - !carry;
                        arith = true;
                        break;
                    case 7:
                        expected = b - a - !carry;
                        c = uint64_t(b) >= uint64_t(a) + !carry;
                        signed_result = sb - sa - !carry;
                        arith = true;
                        break;
                    case 12:
                        expected = a | b;
                        break;
                    case 13:
                        expected = b;
                        break;
                    case 14:
                        expected = a & ~b;
                        break;
                    case 15:
                        expected = ~b;
                        break;
                    }
                    if (arith)
                        v = signed_result > 2147483647ll || signed_result < -2147483648ll;
                    CHECK(cpu.state.r[3] == (test ? 0xabcdefu : expected));
                    CHECK(cpu.state.r[0] == 0xabcdef);
                    CHECK(bool(cpu.state.cpsr & 0x20000000u) == c);
                    CHECK(bool(cpu.state.cpsr & 0x10000000u) == v);
                    CHECK(bool(cpu.state.cpsr & 0x80000000u) == bool(expected >> 31));
                    CHECK(bool(cpu.state.cpsr & 0x40000000u) == (expected == 0));
                }
}
void multiply_test() {
    Bus b(words({0xe0130291, 0xe0243291}));
    Cpu c(b);
    c.state.r[1] = 0xffffffff;
    c.state.r[2] = 2;
    c.step();
    CHECK(c.state.r[3] == 0xfffffffe);
    CHECK(c.state.cpsr & 0x80000000u);
    c.step();
    CHECK(c.state.r[4] == 0xfffffffc);
    throws([] { decode_arm(0xe0010291); }); // Rd == Rm disallowed
}
void thumb_test() {
    // ARM BX R0 -> Thumb MOVS/ADDS/CMP/BNE/BX R1 -> ARM MOV.
    Recorder trace;
    Bus b(words({0xe12fff10, 0x30032007, 0xd100280a, 0x00004708, 0xe3a0202a}), &trace);
    Cpu c(b);
    c.state.r[0] = rom_base + 5;
    c.state.r[1] = rom_base + 16;
    c.step();
    CHECK(c.state.cpsr & 32);
    CHECK(c.state.r[15] == rom_base + 4);
    c.step();
    c.step();
    CHECK(c.state.r[0] == 10);
    c.step();
    CHECK(c.state.cpsr & 0x40000000u);
    CHECK(!c.step().executed);
    c.step();
    CHECK(!(c.state.cpsr & 32));
    CHECK(c.state.r[15] == rom_base + 16);
    c.step();
    CHECK(c.state.r[2] == 42);
    CHECK(trace.events.size() == 7);
    CHECK(trace.events[1].width == 2);
    CHECK(trace.events.back().width == 4);
    Bus loop(words({0x0000e7fe}));
    Cpu c2(loop);
    c2.state.cpsr |= 32;
    c2.step();
    CHECK(c2.state.r[15] == rom_base);
    CHECK(decode_thumb(0xdf00).op == Op::swi);
    // Thumb register ALU: LSL R0,R1; NEG R2,R0; MUL R2,R1.
    Bus alu_bus(words({0x42424088, 0x0000434a}));
    Cpu t(alu_bus);
    t.state.cpsr |= 32;
    t.state.r[0] = 3;
    t.state.r[1] = 2;
    t.step();
    CHECK(t.state.r[0] == 12);
    t.step();
    CHECK(t.state.r[2] == 0xfffffff4);
    t.step();
    CHECK(t.state.r[2] == 0xffffffe8);
}
void thumb_transfer_test() {
    // R1 holds the source, R0 the base. Use maximum offsets for each width.
    Recorder trace;
    Bus b(words({0x6fc267c1, 0x7fc377c1, 0x8fc487c1, 0x9dff91ff}), &trace);
    Cpu c(b);
    c.state.cpsr = 0xf000003f;
    c.state.r[0] = ewram_base;
    c.state.r[1] = 0x1234fedc;
    c.state.r[13] = iwram_base;
    for (int i = 0; i < 8; ++i)
        c.step();
    CHECK(c.state.cpsr == 0xf000003f);
    CHECK(c.state.r[13] == iwram_base);
    CHECK(c.state.r[2] == 0x1234fedc);
    CHECK(c.state.r[3] == 0xdc);
    CHECK(c.state.r[4] == 0xfedc);
    CHECK(c.state.r[5] == 0x1234fedc);
    CHECK(trace.events.size() == 16);
    CHECK(trace.events[1].address == ewram_base + 124);
    CHECK(trace.events[5].address == ewram_base + 31);
    CHECK(trace.events[5].value == 0xdc);
    CHECK(trace.events[9].address == ewram_base + 62);
    CHECK(trace.events[9].width == 2);
    CHECK(trace.events[15].address == iwram_base + 1020);
    CHECK(disassemble(decode_thumb(0x8fc4)) == "LDRH R4, [R0, #0x0000003E]");

    // Both PC positions must point to the same aligned literal.
    Bus literals(words({0x49014801, 0, 0x89abcdef}));
    Cpu t(literals);
    t.state.cpsr |= 32;
    t.step();
    t.step();
    CHECK(t.state.r[0] == 0x89abcdef);
    CHECK(t.state.r[1] == t.state.r[0]);
    Bus odd(words({0x8801}));
    Cpu u(odd);
    u.state.cpsr |= 32;
    u.state.r[0] = ewram_base + 1;
    odd.write(ewram_base, 2, 0xabcd, 0, 0);
    u.step();
    CHECK(u.state.r[1] == 0xcd0000ab);
}
int main() {
    try {
        demo_test();
        arithmetic_test();
        branch_test();
        bus_test();
        open_bus_test();
        transfer_test();
        header_test();
        conditional_test();
        shift_test();
        alu_test();
        multiply_test();
        thumb_test();
        thumb_transfer_test();
        std::cout << "13 test groups passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
