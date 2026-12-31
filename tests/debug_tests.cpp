#include "retrolab/debug.hpp"
#include <iostream>
using namespace retro;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x))                                                                                  \
            throw std::runtime_error(std::to_string(__LINE__) + " failed " #x);                    \
    } while (false)
namespace {
void mixed() {
    Coverage cov(8192);
    cov.on_access({0, rom_base, rom_base, 1, 4, AccessKind::fetch, 4});
    cov.on_access({0, rom_base, rom_base + 0x2000002, 1, 2, AccessKind::read, 8});
    cov.on_access({1, rom_base + 4, rom_base + 8, 3, 4, AccessKind::read, 13, 1});
    cov.on_access({1, rom_base + 4, vram_base, 3, 4, AccessKind::write, 15, 1});
    CHECK(cov.flags(2) == 3 && !cov.flags(4) && cov.flags(9) == 4);
    CHECK(cov.block(0).seen == 8 && cov.block(0).bits == 7 && cov.observed() == 8);
    CHECK(cov.matches(0).size() == 3 && cov.matches(1).empty());
    CHECK(cov.row(2).destination == vram_base && !cov.row(1).destination);
    cov.on_access({2, rom_base, rom_base + 12, 7, 4, AccessKind::read, 20, 1});
    cov.on_access({2, rom_base, ewram_base, 8, 4, AccessKind::write, 24, 1});
    CHECK(!cov.row(3).destination);
}
void demo() {
    Bus bus(video_demo());
    Coverage cov(bus.rom_size());
    Cpu cpu(bus);
    bus.set_trace(&cov);
    unsigned index = 0;
    for (int run = 0; run < 2; ++run) {
        cpu.state.r[15] = rom_base;
        for (int i = 0; i < 20; ++i)
            cpu.step();
        auto list = cov.matches(2);
        CHECK(list.size() == 1);
        index = list.front();
        const auto& a = cov.row(index);
        CHECK(a.start == 128 && a.end == 128 + 76800 && a.channel == 3 &&
              a.destination == vram_base);
        CHECK(a.hits == 19200u * (run + 1) && a.first < a.last);
        CHECK(cov.observed() == 76924 && !cov.flags(76));
    }
    const auto& a = cov.row(index);
    auto cycles = bus.cycles(), hits = a.hits;
    for (unsigned y = 0; y < 160; ++y)
        for (unsigned x = 0; x < 240; ++x)
            CHECK(unsigned(Preview{}.pixel(bus, a.start, a.end, x, y)) ==
                  bus.peek(vram_base + 2 * (y * 240 + x), 2));
    CHECK(bus.cycles() == cycles && a.hits == hits);
    bus.set_trace(nullptr);
    auto before = cov.observed();
    bus.read(rom_base + 76, 4, AccessKind::read, 0, 0);
    CHECK(cov.observed() == before);
}
void preview() {
    std::vector<uint8_t> data(128);
    data[0] = 0x21;
    data[32] = 3;
    data[64] = 4;
    Bus b(data);
    for (unsigned i : {17, 18, 19, 33, 260})
        b.write(palette_base + i * 2, 2, i, 0, 0);
    Preview p{Format::tile4, 1, false};
    CHECK(p.pixel(b, 0, 128, 0, 0) == 17 && p.pixel(b, 0, 128, 1, 0) == 18);
    CHECK(p.pixel(b, 0, 128, 8, 0) == 19 && p.pixel(b, 0, 32, 8, 0) == -1);
    p = {Format::tile8, 0, true};
    CHECK(p.pixel(b, 0, 128, 8, 0) == 260);
    p = {Format::indexed};
    CHECK(p.pixel(b, 0, 128, 0, 0) == 33);
    CHECK(Preview{}.pixel(b, 0, 1, 0, 0) == -1);
}
void player_search() {
    Bus bus({1, 2, 3, 4});
    using F = RamSearch::Filter;
    RamSearch search;
    for (unsigned width : {1, 2, 4}) {
        search.width = width;
        bus.write(iwram_base + 12, width, 41, 0, 0);
        search.begin(bus, {});
        CHECK(search.rows.size() == 294912 / width);
        bus.write(iwram_base + 12, width, 50, 0, 0);
        bus.write(ewram_base + 12, width, 50, 0, 0);
        auto now = bus.cycles();
        CHECK(search.narrow(bus, {}, F::up));
        CHECK(bus.cycles() == now);
        CHECK(search.rows.back().address == iwram_base + 12);
        CHECK(search.rows.back().sample == 50 && search.rows.back().previous == 41);
        bus.write(iwram_base + 12, width, 39, 0, 0);
        CHECK(search.narrow(bus, {}, F::down) && search.rows.size() == 1);
        CHECK(search.narrow(bus, {}, F::same) && search.rows.size() == 1);
        CHECK(search.narrow(bus, {}, F::changed) && search.rows.empty());
        search.signedValues = true;
        CHECK(search.number(0xffffffff) == -1);
        search.signedValues = false;
    }
}
void player_motion() {
    Bus b({1, 2, 3, 4});
    RamSearch s;
    using F = RamSearch::Filter;
    PlayerTarget t{90, 100, 16, 16, 9};
    b.write(io_base, 2, 0x100, 0, 0);
    b.write(io_base + 16, 2, 510, 0, 0);
    s.begin(b, t);
    CHECK(!s.narrow(b, {}, F::followX));
    CHECK(!s.narrow(b, t, F::followX));
    b.write(io_base + 16, 2, 10, 0, 0);
    b.write(ewram_base + 32, 2, 12, 0, 0);
    b.write(iwram_base, 2, 50, 0, 0);
    CHECK(s.narrow(b, t, F::followX));
    CHECK(s.rows.size() == 1 && s.rows[0].address == ewram_base + 32);
    t.y -= 10;
    b.write(ewram_base + 32, 2, 2, 0, 0);
    CHECK(s.narrow(b, t, F::followY) && s.rows.size() == 1);
}
void player_slots() {
    Bus other({1, 2, 3, 4});
    std::array<Video::Sprite, 2> sprites{{{7, 16, 16, 104, 90, 0, 0}, {12, 16, 16, 120, 90, 2, 2}}};
    CHECK(!locate_player(other, sprites).valid());
    CHECK(locate_player(other, sprites, 12).y == 120);
    other.write(vram_base + 0x10000, 2, 1, 0, 0);
    CHECK(pick_sprite(other.video(), sprites, 90, 104) == 7);
    CHECK(pick_sprite(other.video(), sprites, 91, 104) == -1);
}
void limits() {
    Coverage c(32768);
    for (unsigned i = 0; i <= Coverage::limit; ++i)
        c.on_access({i, i, rom_base + i * 4, 0, 1, AccessKind::read, i});
    CHECK(c.truncated() && c.observed() == Coverage::limit + 1);
    CHECK(c.flags(16384) == Coverage::data);
}
} // namespace
int main() {
    try {
        mixed();
        demo();
        preview();
        limits();
        player_search();
        player_motion();
        player_slots();
        std::cout << "7 debugger groups passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
