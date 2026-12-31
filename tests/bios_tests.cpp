#include "retrolab/core.hpp"
#include <iostream>
using namespace retro;
namespace {
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x))                                                                                  \
            throw std::runtime_error(std::to_string(__LINE__) + " failed " #x);                    \
    } while (false)
void transfers() {
    Bus b({0, 0, 12, 0xef, 11, 0xdf, 12, 0xdf});
    Cpu c(b);
    auto& r = c.state.r;
    r[0] = iwram_base;
    r[1] = ewram_base;
    r[2] = 0x1000001;
    b.write(r[0], 4, 0x12345678, 0, 0);
    c.step();
    CHECK(r[15] == rom_base + 4 && b.peek(ewram_base + 28, 4) == 0x12345678);
    CHECK(!b.peek(ewram_base + 32, 4));
    c.set_cpsr(0x3f);
    r[2] = 1;
    r[1] = vram_base;
    c.step();
    CHECK(b.peek(vram_base, 4) == 0x5678);
    for (int i = 0; i < 8; ++i)
        b.write(iwram_base + 4 * i, 4, 100 + i, 0, 0);
    r[1] = iwram_base + 4;
    r[2] = 8;
    c.step();
    for (int i = 0; i < 8; ++i)
        CHECK(b.peek(iwram_base + 4 + 4 * i, 4) == 100u + i);
    b.map_vectors(std::vector<uint8_t>(32));
    r[15] = rom_base + 6;
    c.step();
    CHECK(r[15] == 8 && c.spsr() == 0x3f);
}
void math_services() {
    Bus b({6, 0xdf, 7, 0xdf, 15, 0xdf, 14, 0xdf, 1, 0xdf});
    Cpu c(b);
    auto& r = c.state.r;
    c.set_cpsr(0x3f);
    r[0] = -17;
    r[1] = 5;
    c.step();
    CHECK(r[0] == uint32_t(-3) && r[1] == uint32_t(-2) && r[3] == 3);
    r[0] = -1;
    r[1] = 0x80000000;
    c.step();
    CHECK(r[0] == r[3] && r[3] == 0x80000000 && !r[1]);
    r[0] = ewram_base;
    r[1] = iwram_base;
    r[2] = 1;
    r[3] = 8;
    b.write(r[0], 4, 0x02000100, 0, 0);
    b.write(r[0] + 4, 2, 0x4000, 0, 0);
    c.step();
    CHECK(b.peek(r[1], 2) == 0 && b.peek(r[1] + 8, 2) == 0xff00 && b.peek(r[1] + 16, 2) == 512);
    b.write(r[0], 4, 4096, 0, 0);
    b.write(r[0] + 8, 4, 0x00030002, 0, 0);
    b.write(r[0] + 12, 4, 0x01000100, 0, 0);
    b.write(r[0] + 4, 4, 8192, 0, 0);
    c.step();
    CHECK(b.peek(r[1] + 8, 4) == 3584 && b.peek(r[1] + 12, 4) == 7424);
    r[0] = 0x20;
    c.step();
    CHECK(b.peek(io_base + 0x134, 2) == 0x8000);
}
void irq_bridge() {
    Bus b({0, 0, 0xa0, 0xe1});
    Cpu c(b);
    c.set_cpsr(0x12);
    c.state.r[13] = iwram_base + 256;
    c.set_cpsr(31);
    b.write(iwram_base + 0x7ffc, 4, iwram_base, 0, 0);
    b.write(iwram_base, 4, 0xe12fff1e, 0, 0); // BX LR
    c.state.r[0] = 99;
    c.exception(Exception::irq);
    for (int i = 0; i < 7; ++i)
        c.step();
    CHECK(c.state.r[15] == rom_base && c.state.r[0] == 99 && c.state.cpsr == 31);
}
void serial(unsigned bits) {
    Bus b({'E', 'E', 'P', 'R', 'O', 'M', '_', 'V'});
    constexpr unsigned port = 0x0d000000;
    auto transfer = [&](unsigned from, unsigned to, unsigned n) {
        b.write(io_base + 0xd4, 4, from, 0, 0);
        b.write(io_base + 0xd8, 4, to, 0, 0);
        b.write(io_base + 0xdc, 4, 0x80000000 | n, 0, 0);
        b.service_dma(0, 0);
    };
    auto command = [&](bool load, unsigned address) {
        unsigned n = 0;
        auto send = [&](unsigned v) { b.write(iwram_base + 2 * n++, 2, v & 1, 0, 0); };
        send(1);
        send(load);
        for (unsigned i = bits; i > 0; --i)
            send(address >> (i - 1));
        if (!load)
            for (int i = 0; i < 64; ++i)
                send(i % 3 == 1);
        send(0);
        transfer(iwram_base, port, n);
        if (load)
            transfer(port, ewram_base, 68);
    };
    unsigned block = bits == 6 ? 17 : 817;
    command(false, block);
    CHECK(b.peek(port, 2) == 1);
    command(true, block + 1);
    CHECK(b.peek(ewram_base + 8, 2) == 1);
    command(true, block);
    for (int i = 0; i < 64; ++i)
        CHECK(b.peek(ewram_base + 8 + 2 * i, 2) == unsigned(i % 3 == 1));
}
} // namespace
int main() {
    try {
        transfers();
        math_services();
        irq_bridge();
        serial(6);
        serial(14);
        std::cout << "5 BIOS and EEPROM groups passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
