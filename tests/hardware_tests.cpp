#include "retrolab/core.hpp"
#include <iostream>
#include <utility>
using namespace retro;
namespace {
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x))                                                                                  \
            throw std::runtime_error(std::to_string(__LINE__) + " failed " #x);                    \
    } while (false)
struct Log : TraceSink {
    std::vector<AccessEvent> events;
    void on_access(const AccessEvent& event) override {
        events.push_back(event);
    }
};
// Original cartridge snippets. Emit little-endian instructions, then literal pools.
struct Program {
    std::vector<uint8_t> bytes;
    std::vector<std::pair<unsigned, uint32_t>> pool;
    void emit(uint32_t op) {
        for (unsigned i = 0; i < 4; ++i)
            bytes.push_back(uint8_t(op >> (8 * i)));
    }
    void literal(unsigned reg, uint32_t value) {
        pool.emplace_back(bytes.size(), value);
        emit(0xe59f0000 | (reg << 12));
    }
    void write(uint32_t address, uint32_t value) {
        literal(0, address);
        literal(1, value);
        emit(0xe5801000); // STR R1,[R0]
    }
    std::vector<uint8_t> finish() {
        emit(0xeafffffe);
        emit(0);
        for (auto [pos, value] : pool) {
            unsigned offset = bytes.size() - pos - 8;
            CHECK(offset < 4096);
            bytes[pos] = uint8_t(offset);
            bytes[pos + 1] |= offset >> 8;
            emit(value);
        }
        return bytes;
    }
};
void cpu_transfers() {
    Program p;
    p.emit(0xb5034680); // MOV R8,R0 / PUSH {R0,R1,LR}
    p.emit(0x59035081); // STR R1,[R0,R2] / LDR R3,[R0,R4]
    p.emit(0x5f865785); // LDRSB R5,[R0,R6] / LDRSH R6,[R0,R6]
    p.emit(0xbd032000); // MOVS R0,#0 / POP {R0,R1,PC}
    p.emit(0xf800f000); // BL to next pair
    p.emit(0xc8c0c003); // STMIA R0!,{R0,R1} / LDMIA R0!,{R6,R7}
    Bus b(p.bytes);
    Cpu c(b);
    auto& r = c.state.r;
    c.set_cpsr(0x3f);
    r[0] = ewram_base;
    r[1] = 0x1234abcd;
    r[13] = iwram_base + 128;
    r[14] = rom_base + 17;
    for (int i = 0; i < 8; ++i)
        c.step();
    CHECK(r[8] == ewram_base && r[0] == ewram_base && r[3] == r[1]);
    CHECK(r[5] == 0xffffffcd && r[6] == 0xffffabcd);
    CHECK(r[13] == iwram_base + 128 && r[15] == rom_base + 16);
    c.step();
    c.step();
    CHECK(r[14] == rom_base + 21 && r[15] == rom_base + 20);
    b.write(ewram_base + 8, 4, 42, 0, 0);
    c.step();
    c.step();
    CHECK(r[6] == 42 && r[0] == ewram_base + 16);
    CHECK(b.peek(ewram_base, 4) == ewram_base && b.peek(ewram_base + 4, 4) == r[1]);
    Program arm;
    arm.emit(0xe4801004); // STR R1,[R0],#4
    arm.emit(0xe5302004); // LDR R2,[R0,#-4]!
    arm.emit(0xe1d030f0); // LDRSH R3,[R0]
    arm.emit(0xe1004095); // SWP R4,R5,[R0]
    arm.emit(0xe92d001e);
    arm.emit(0xe8bd01e0); // STMDB / LDMIA
    arm.emit(0xe7805106); // STR R5,[R0,R6,LSL #2]
    Bus ab(arm.bytes);
    Cpu ac(ab);
    auto& a = ac.state.r;
    a[0] = iwram_base;
    a[1] = 0xdead8000;
    a[5] = 42;
    a[13] = ewram_base + 128;
    for (int i = 0; i < 6; ++i)
        ac.step();
    CHECK(a[0] == iwram_base && ab.peek(iwram_base, 4) == 42);
    CHECK(a[5] == a[1] && a[6] == a[1] && a[7] == 0xffff8000 && a[8] == a[1]);
    a[6] = 3;
    ac.step();
    CHECK(ab.peek(iwram_base + 12, 4) == a[1]);
}
void modes() {
    Program p;
    p.emit(0xe0832190);
    p.emit(0xe0a32190); // UMULL, UMLAL
    p.emit(0xe0c32190);
    p.emit(0xe0e32190); // SMULL, SMLAL
    p.emit(0xe321f012);
    p.emit(0xe10f4000); // MSR CPSR_c,#IRQ / MRS R4,CPSR
    p.emit(0xe16ff005);
    p.emit(0xe14f6000); // MSR SPSR_fsxc,R5 / MRS R6,SPSR
    p.emit(0xe1b0f00e); // MOVS PC,LR
    Bus b(p.bytes);
    Cpu c(b);
    auto& r = c.state.r;
    r[0] = 0xffffffff;
    r[1] = 2;
    r[5] = 0x8000003f;
    r[13] = 123;
    c.step();
    CHECK(r[3] == 1 && r[2] == 0xfffffffe);
    c.step();
    CHECK(r[3] == 3 && r[2] == 0xfffffffc);
    c.step();
    CHECK(r[3] == 0xffffffff && r[2] == 0xfffffffe);
    c.step();
    CHECK(r[3] == 0xffffffff && r[2] == 0xfffffffc);
    c.step();
    c.step();
    CHECK(r[4] == 18 && r[13] == 0);
    c.step();
    c.step();
    CHECK(r[6] == r[5]);
    r[14] = rom_base + 3;
    c.step();
    CHECK(r[13] == 123 && r[15] == rom_base + 2 && c.state.cpsr == r[5]);
    r[8] = 77;
    c.exception(Exception::fiq);
    CHECK(!r[8] && r[15] == 28 && r[14] == rom_base + 6);
    c.set_cpsr(c.spsr());
    CHECK(r[8] == 77);
    c.exception(Exception::data_abort);
    CHECK(r[14] == 36 && r[15] == 16);
    c.exception(Exception::prefetch_abort);
    CHECK(r[14] == 20 && r[15] == 12);
    c.exception(Exception::undefined);
    CHECK(r[15] == 4 && (c.state.cpsr & 31) == 27);
    c.exception(Exception::reset);
    CHECK(!r[15] && (c.state.cpsr & 255) == 0xd3);
}
void thumb_exception_return() {
    Program p, v;
    p.emit(0xde00df01); // SWI, then undefined
    v.emit(0);
    v.emit(0xe1b0f00e); // UND: MOVS PC,LR
    v.emit(0xe8fd8000); // SVC: LDMIA SP!,{PC}^
    Bus b(p.bytes);
    b.map_vectors(v.bytes);
    Cpu c(b);
    c.set_cpsr(0x3f);
    c.state.r[13] = 123;
    c.step();
    CHECK(c.state.r[14] == rom_base + 2 && c.state.r[15] == 8);
    c.state.r[13] = iwram_base;
    b.write(iwram_base, 4, c.state.r[14], 0, 0);
    c.step();
    CHECK(c.state.r[15] == rom_base + 2 && c.state.r[13] == 123);
    c.step();
    CHECK(c.state.r[15] == 4 && c.state.r[14] == rom_base + 4);
    c.step();
    CHECK(c.state.r[15] == rom_base + 4 && c.state.cpsr == 0x3f);
    c.set_cpsr(0x13);
    CHECK(c.state.r[13] == iwram_base + 4);
}
void timer_irq() {
    Program p, vectors;
    p.write(io_base + 0x200, 8);
    p.write(io_base + 0x208, 1);
    p.literal(2, io_base + 0x202);
    p.literal(3, 8);
    p.write(io_base + 0x100, 0x00c0ffc0); // 64 clocks to overflow
    auto loop = rom_base + p.bytes.size();
    for (int i = 0; i < 6; ++i)
        vectors.emit(0);
    vectors.emit(0xe1c230b0); // STRH R3,[R2] clears timer IF
    vectors.emit(0xe2544000); // SUBS R4,R4,#0 changes flags
    vectors.emit(0xe25ef004); // SUBS PC,LR,#4
    Bus b(p.finish());
    b.map_vectors(vectors.bytes);
    Cpu c(b);
    for (int i = 0; i < 40 && !b.irq_pending(); ++i)
        c.step();
    CHECK(b.irq_pending() && c.state.r[15] == loop);
    CHECK(c.step().address == 24 && !b.irq_pending());
    CHECK(c.state.cpsr == 0x92 && c.spsr() == 31);
    c.step();
    c.step();
    CHECK(c.state.cpsr == 31 && c.state.r[15] == loop);
    Program chain;
    for (int i = 3; i >= 1; --i)
        chain.write(io_base + 0x100 + i * 4, 0x00c4ffff);
    chain.write(io_base + 0x100, 0x0081fffe);
    Bus cb(chain.finish());
    Cpu cc(cb);
    for (int i = 0; i < 12; ++i)
        cc.step();
    cb.advance(127);
    CHECK(cb.peek(io_base + 0x100, 2) == 65535 && !cb.peek(io_base + 0x202, 2));
    cb.advance(1);
    CHECK(cb.peek(io_base + 0x202, 2) == 0x70);
    cb.write(io_base + 0x202, 1, 0x20, 0, 0);
    CHECK(cb.peek(io_base + 0x202, 2) == 0x50);
}
void dma_programs() {
    for (int i = 0; i < 4; ++i) {
        Program p;
        auto channel = io_base + 0xb0 + i * 12;
        p.write(iwram_base, 0xdeadbeef);
        p.write(iwram_base + 4, 0x01234567);
        p.write(channel, iwram_base);
        p.write(channel + 4, ewram_base);
        p.write(channel + 8, i % 2 ? 0xc4000002 : 0xc0000004);
        Log log;
        Bus b(p.finish(), &log);
        Cpu c(b);
        for (int j = 0; j < 15; ++j)
            c.step();
        CHECK(b.peek(ewram_base, 4) == 0xdeadbeef && b.peek(ewram_base + 4, 4) == 0x01234567);
        CHECK(b.peek(io_base + 0x202, 2) == (256u << i) && !(b.peek(channel + 10, 2) & 0x8000));
        CHECK(log.events.back().dma_channel == i && log.events.back().cycle == b.cycles());
    }
    Program video;
    video.write(io_base + 4, 0x0138); // VBlank, HBlank, line 1
    video.write(iwram_base, 0x22221111);
    for (unsigned i = 0; i < 2; ++i) {
        auto ch = io_base + 0xb0 + i * 12;
        video.write(ch, iwram_base);
        video.write(ch + 4, ewram_base + 4 * i);
        video.write(ch + 8, i ? 0x90000001 : 0xa2600001);
    }
    Bus b(video.finish());
    Cpu c(b);
    for (int i = 0; i < 24; ++i)
        c.step();
    CHECK(!b.peek(ewram_base, 4));
    while (b.cycles() < 1006)
        c.step();
    CHECK(b.peek(ewram_base, 2) == 0x1111);
    while (b.cycles() < 2238)
        c.step();
    CHECK(b.peek(ewram_base, 2) == 0x2222);
    while (b.cycles() < 197120)
        c.step();
    CHECK(b.peek(ewram_base + 4, 2) == 0x1111 && b.peek(io_base + 6, 2) == 160);
    CHECK((b.peek(io_base + 0x202, 2) & 7) == 7);
}
void sound_dma() {
    for (unsigned i = 0; i < 2; ++i) {
        Program p;
        unsigned channel = io_base + 0xbc + 12 * i;
        p.write(iwram_base, 0x44332211);
        p.write(io_base + 0x84, 128);
        p.write(io_base + 0x80, i ? 0x70000000 : 0x03000000);
        p.write(channel, iwram_base);
        p.write(channel + 4, io_base + 0xa0 + 4 * i);
        p.write(channel + 8, 0xf3000001); // fixed source, repeat, IRQ, count ignored
        p.write(io_base + 0x100 + 4 * i, 0x0080ff80);
        Bus b(p.finish());
        Cpu c(b);
        for (int j = 0; j < 21; ++j)
            c.step();
        CHECK(!b.fifo_level(i));
        b.advance(128);
        b.service_dma(0, 0);
        CHECK(b.fifo_level(i) == 16 && !b.fifo_level(1 - i));
        CHECK(b.peek(io_base + 0x202, 2) == (0x200u << i));
        b.advance(122);
        b.service_dma(0, 0);
        CHECK(b.fifo_sample(i) == 0x11 && b.fifo_level(i) == 31);
        b.advance(118);
        CHECK(b.fifo_sample(i) == 0x22 && b.fifo_level(i) == 30);
        b.write(io_base + 0x83, 1, i ? 0x80 : 8, 0, 0);
        CHECK(!b.fifo_level(i));
    }
}
void capture_dma() {
    Program p;
    p.write(iwram_base, 0xabcd);
    p.write(io_base + 0xd4, iwram_base);
    p.write(io_base + 0xd8, ewram_base);
    p.write(io_base + 0xdc, 0xb3000001);
    Bus b(p.finish());
    Cpu c(b);
    for (int j = 0; j < 12; ++j)
        c.step();
    for (unsigned line = 0; line <= 162; ++line) {
        b.advance(line * 1232 + 1006 - b.cycles());
        b.service_dma(0, 0);
        if (line < 2)
            CHECK(!b.peek(ewram_base, 2));
        else if (line < 162)
            CHECK(b.peek(ewram_base + (line - 2) * 2, 2) == 0xabcd);
    }
    CHECK(!b.peek(ewram_base + 320, 2) && !(b.peek(io_base + 0xde, 2) & 0x8000));
}
void cart_dma() {
    Program p;
    p.write(io_base + 0xd4, rom_base);
    p.write(io_base + 0xd8, ewram_base);
    p.write(io_base + 0xdc, 0xcc000002);
    Bus b(p.finish());
    Cpu c(b);
    for (int j = 0; j < 9; ++j)
        c.step();
    CHECK(!b.peek(ewram_base, 4));
    b.gamepak_drq();
    c.step();
    CHECK(b.peek(ewram_base, 4) == b.peek(rom_base, 4));
    CHECK(!b.peek(ewram_base + 4, 4) && !b.peek(io_base + 0x202, 2));
    b.gamepak_drq();
    c.step();
    CHECK(b.peek(ewram_base + 4, 4) == b.peek(rom_base + 4, 4));
    CHECK(b.peek(io_base + 0x202, 2) == 0x800 && !(b.peek(io_base + 0xde, 2) & 0x8000));
}
void priority_dma() {
    Program p;
    p.write(io_base + 0xb0, iwram_base);
    p.write(io_base + 0xb4, ewram_base + 2048);
    p.write(io_base + 0xb8, 0xa0000001);
    p.write(io_base + 0xd4, iwram_base);
    p.write(io_base + 0xd8, ewram_base);
    p.write(io_base + 0xdc, 0x80000200); // crosses HBlank
    Log trace;
    Bus b(p.finish(), &trace);
    Cpu c(b);
    for (int j = 0; j < 18; ++j)
        c.step();
    std::vector<int> owners;
    for (auto& event : trace.events)
        if (event.dma_channel >= 0 && (owners.empty() || owners.back() != event.dma_channel))
            owners.push_back(event.dma_channel);
    CHECK(owners == std::vector<int>({3, 0, 3}));
}
void prefetch() {
    Program p;
    p.write(io_base + 0x204, 0x4000);
    for (int j = 0; j < 6; ++j)
        p.emit(0xe1a00000);
    Bus b(p.finish());
    Cpu c(b);
    for (int j = 0; j < 4; ++j)
        c.step();
    b.advance(100);
    for (int j = 0; j < 5; ++j) {
        auto now = b.cycles();
        c.step();
        CHECK(b.cycles() - now == (j == 4 ? 6 : 1));
    }
    b.write(0x03fffffc, 4, 123, 0, 0);
    CHECK(b.peek(iwram_base + 0x7ffc, 4) == 123);
    b.write(ewram_base, 2, 789, 0, 0);
    CHECK(b.peek(ewram_base + 0x40000, 2) == 789);
}
void vector_protection() {
    Program p, v;
    p.emit(0xef000000); // SWI
    p.emit(0xe5901000); // LDR R1,[R0] outside the vectors
    v.emit(0x12345678);
    v.emit(0);
    v.emit(0xe1b0f00e);
    Bus b(p.bytes);
    b.map_vectors(v.bytes);
    Cpu c(b);
    c.step();
    c.step();
    CHECK(b.peek(0, 4) == 0x12345678);
    c.step();
    CHECK(c.state.r[1] == 0xe1b0f00e);
    CHECK(b.read(1, 1, AccessKind::read, rom_base, 3) == 0xf0);
    CHECK(b.read(2, 2, AccessKind::read, rom_base, 3) == 0xe1b0);
    Program branch;
    branch.emit(0xeaffffff); // B to the next ARM instruction still flushes
    branch.emit(0xe1a00000);
    Bus bb(branch.bytes);
    Cpu cc(bb);
    cc.step();
    cc.step();
    CHECK(bb.cycles() == 18);
}
void timing() {
    Program p;
    p.write(io_base + 0x204, 0x18);
    p.emit(0xe1a00000);
    Bus b(p.finish());
    Cpu c(b);
    auto now = b.cycles();
    CHECK(b.peek(rom_base, 4) != 0 && b.cycles() == now);
    c.step();
    CHECK(b.cycles() == 17); // fetch + literal + internal cycle
    c.step();
    c.step();
    now = b.cycles();
    c.step();
    CHECK(b.cycles() - now == 5);
    now = b.cycles();
    c.step();
    CHECK(b.cycles() - now == 6); // sequential branch + refill
    CHECK(b.peek(rom_base + 0x2000000, 4) == b.peek(rom_base, 4));
}
} // namespace
int main() {
    try {
        cpu_transfers();
        modes();
        thumb_exception_return();
        timer_irq();
        dma_programs();
        timing();
        sound_dma();
        capture_dma();
        cart_dma();
        priority_dma();
        prefetch();
        vector_protection();
        std::cout << "12 CPU and hardware groups passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
