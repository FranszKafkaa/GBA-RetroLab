#include "retrolab/core.hpp"
#include <iostream>
using namespace retro;
namespace {
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x))                                                                                  \
            throw std::runtime_error(std::to_string(__LINE__) + " failed " #x);                    \
    } while (false)
struct Scene {
    Bus b{{}};
    void write(uint32_t a, uint32_t data, int width = 2) {
        b.write(a, width, data, 0, 0);
    }
    void io(unsigned n, unsigned data) {
        write(io_base + n, data);
    }
    void pal(unsigned idx, int color) {
        write(palette_base + 2 * idx, color);
    }
    void v(unsigned off, int value) {
        write(vram_base + off, value);
    }
    void show(unsigned display) {
        io(0, display);
        b.advance(280896 - b.cycles() % 280896);
        b.advance(197120);
    }
    int pixel(int x = 0, int y = 0) {
        return b.video().frame()[240 * y + x];
    }
    void identity() {
        io(0x20, 256);
        io(0x26, 256);
    }
    void sprite(int index, int a, int x, int c) {
        unsigned base = oam_base + index * 8;
        write(base, a);
        write(base + 2, x);
        write(base + 4, c);
    }
    void hide() {
        for (int i = 0; i < 128; ++i)
            write(oam_base + i * 8, 512);
    }
};
void memory() {
    Scene s;
    s.write(palette_base + 1, 0x42, 1);
    CHECK(s.b.peek(palette_base + 1024, 2) == 0x4242);
    s.write(vram_base + 3, 0x31, 1);
    CHECK(s.b.peek(vram_base + 2, 2) == 0x3131);
    s.write(oam_base, 3, 1);
    CHECK(!s.b.peek(oam_base, 2));
    s.v(0x18000, 0xabcd);
    s.write(vram_base + 0x10000, 0, 1);
    CHECK(s.b.peek(vram_base + 0x10000, 2) == 0xabcd);
    s.io(0, 3);
    s.write(vram_base + 0x10000, 7, 1);
    CHECK(s.b.peek(vram_base + 0x10000, 2) == 0x707);
    s.io(0x132, 0xc003);
    s.b.set_keys(1);
    CHECK(!s.b.peek(io_base + 0x202, 2));
    s.b.set_keys(3);
    CHECK(s.b.peek(io_base + 0x130, 2) == 1020 && s.b.peek(io_base + 0x202, 2) == 4096);
}
void bitmap() {
    Scene s;
    s.identity();
    s.pal(0, 123);
    s.pal(2, 456);
    s.v(0, 0x801f);
    s.v(240 * 160 * 2 - 2, 0x7c00);
    s.show(0x403);
    CHECK(s.pixel() == 31 && s.pixel(239, 159) == 0x7c00);
    s.v(0xa000, 0x0200);
    s.show(0x414);
    CHECK(s.pixel() == 123 && s.pixel(1) == 456);
    s.v(0xa000, 345);
    s.v(0x13ffe, 678);
    s.show(0x415);
    CHECK(s.pixel() == 345 && s.pixel(159, 127) == 678 && s.pixel(160, 127) == 123 &&
          s.pixel(0, 128) == 123);
    s.show(128);
    CHECK(s.pixel() == 32767);
}
void tiles() {
    Scene s;
    s.pal(33, 31);
    s.pal(3, 1024);
    s.io(8, 0xc100);
    s.io(16, 256);
    s.io(18, 256);
    s.v(8192, 0x2c01);
    s.v(62, 0x1000);
    s.show(0x100);
    CHECK(s.pixel() == 31 && !s.pixel(1));
    s.io(8, 0x180);
    s.io(16, 0);
    s.io(18, 0);
    s.v(2048, 1);
    s.v(64, 3);
    s.show(0x101);
    CHECK(s.pixel() == 1024);
    s.io(12, 0x2200);
    s.identity();
    s.io(0x28, 0xff00);
    s.io(0x2a, 0xfff);
    s.v(4096 + 14, 0x0100);
    s.v(70, 0x0300);
    s.show(0x402);
    CHECK(s.pixel() == 1024);
    s.io(12, 0x200);
    s.show(0x402);
    CHECK(!s.pixel());
    s.io(0x28, 0);
    s.io(0x2a, 0);
    s.io(0x20, 0);
    s.io(0x24, 256);
    s.v(4096, 1);
    s.v(72, 3);
    s.show(0x401);
    CHECK(s.pixel(1) == 1024);
}
void sprites() {
    Scene s;
    s.hide();
    s.pal(273, 31);
    s.pal(258, 992);
    s.sprite(0, 0, 0x3000, 0x1000);
    s.v(0x1001e, 0x1000);
    s.show(0x1000);
    CHECK(s.pixel() == 31 && !s.pixel(1));
    s.sprite(1, 0x2000, 0, 2);
    s.v(0x10040, 2);
    s.show(0x1000);
    CHECK(s.pixel() == 31);
    s.sprite(0, 0, 0x3000, 0x1400);
    s.show(0x1000);
    CHECK(s.pixel() == 992);
    s.sprite(1, 0x2300, 0, 2);
    s.write(oam_base + 6, 256);
    s.write(oam_base + 30, 256);
    s.show(0x1040);
    CHECK(s.pixel(4, 4) == 992 && !s.pixel(5, 4));
    s.sprite(1, 0x2000, 0x4000, 2);
    s.v(0x100c0, 2);
    s.show(0x1040);
    CHECK(s.pixel(0, 8) == 992);
    s.show(0x1000);
    CHECK(!s.pixel(0, 8));
}
void sprite_inspection() {
    Scene s;
    s.hide();
    s.pal(289, 0x1234);
    s.pal(258, 0x4567);
    s.v(0x10000, 1);
    s.v(0x10040, 2);
    s.sprite(0, 0, 0x1000, 0x2000); // 4bpp, bank 2 and horizontal flip
    s.sprite(1, 0x2000, 0, 2);      // 8bpp
    s.sprite(2, 160, 0, 0);         // hidden below the screen
    s.sprite(3, 0, 240, 0);         // hidden at right
    s.sprite(4, 0, 0, 6);           // transparent tile
    CHECK(s.b.video().sprites().empty());
    s.io(0, 0x1000);
    auto cycles = s.b.cycles();
    const auto& video = s.b.video();
    auto list = video.sprites();
    CHECK(list.size() == 2 && list[0].id == 0 && list[1].tile == 2);
    CHECK(video.sprite_color(list[0], 0, 0) == -1);
    CHECK(video.sprite_color(list[0], 7, 0) == 0x1234);
    CHECK(video.sprite_color(list[1], 0, 0) == 0x4567);
    CHECK(s.b.cycles() == cycles);
}
void effects() {
    Scene s;
    s.identity();
    s.pal(0, 31 << 10);
    s.v(0, 31);
    s.v(2, 992);
    s.io(0x50, 0x2044);
    s.io(0x52, 0x0808);
    s.show(0x403);
    CHECK(s.pixel() == (15 | (15 << 10)));
    s.io(0x50, 0x84);
    s.io(0x54, 16);
    s.show(0x403);
    CHECK(s.pixel() == 32767);
    s.io(0x50, 0xc4);
    s.show(0x403);
    CHECK(!s.pixel());
    s.io(0x50, 0);
    s.io(0x4c, 0x11);
    s.io(12, 64);
    s.show(0x403);
    CHECK(s.pixel(1, 1) == 31);
    s.io(0x40, 1);
    s.io(0x44, 1);
    s.io(0x48, 4);
    s.show(0x2403);
    CHECK(s.pixel() == 31 && s.pixel(1) == (31 << 10));
    s.hide();
    s.sprite(0, 0x800, 0, 512);
    s.v(0x14000, 1);
    s.io(0x4a, 0x400);
    s.show(0x9403);
    CHECK(s.pixel() == 31 && s.pixel(1) == (31 << 10));
    s.sprite(0, 0x400, 0, 512);
    s.pal(257, 992);
    s.io(0x50, 0x400);
    s.show(0x1403);
    CHECK(s.pixel() == (15 | (15 << 5)));
}
void scanlines() {
    Scene s;
    s.io(0, 0);
    s.pal(0, 1);
    s.b.advance(960 - s.b.cycles());
    s.pal(0, 2);
    s.b.advance(197119 - s.b.cycles());
    CHECK(!s.b.video().frames());
    s.b.advance(1);
    CHECK(s.b.video().frames() == 1 && s.pixel() == 1 && s.pixel(0, 1) == 2);
}
void widescreen() {
    using Aspect = Video::Aspect;
    Scene s;
    s.hide();
    s.pal(1, 31);
    s.pal(2, 992);
    s.pal(257, 31744);
    // A 512px tilemap contains distinct tiles just outside the GBA viewport.
    s.io(8, 0x4100);
    s.v(4096 + 31 * 2, 1);
    s.v(2048 + 30 * 2, 2);
    s.v(32, 0x1111);
    s.v(34, 0x1111);
    s.v(64, 0x2222);
    s.v(66, 0x2222);
    s.v(0x10000, 0x1111);
    s.v(0x10002, 0x1111);
    s.sprite(0, 0, 490, 0);
    s.sprite(1, 0, 254, 0);
    s.show(0x1100);
    const auto& v = s.b.video();
    auto cycles = s.b.cycles();
    uint16_t row[Video::full];
    for (auto aspect : {Aspect::original, Aspect::wide10, Aspect::wide9}) {
        int pad = (Video::columns(aspect) - 240) / 2;
        for (int y = 0; y < 160; ++y) {
            v.copy_row(y, aspect, row);
            for (int x = 0; x < 240; ++x)
                CHECK(row[pad + x] == s.pixel(x, y));
        }
        v.copy_row(0, aspect, row);
        if (pad)
            CHECK(row[pad - 1] == 31 && row[pad + 240] == 992);
        if (pad == 22)
            CHECK(row[0] == 31744 && row[283] == 31744);
        CHECK(row[pad] == 0 && row[pad + 239] == 0);
    }
    CHECK(cycles == s.b.cycles());
    s.identity();
    s.v(0, 31);
    s.pal(0, 123);
    s.show(0x403);
    v.copy_row(0, Aspect::wide9, row);
    CHECK(row[21] == 123 && row[22] == 31 && row[262] == 123);
    s.io(0x28, 256);
    s.show(0x403);
    v.copy_row(0, Aspect::wide10, row);
    CHECK(row[7] == 31); // affine BG reaches a source pixel beyond the left edge
}
void pixel_provenance() {
    Scene s;
    s.b.set_pixel_capture(true);
    s.pal(1, 31);
    s.io(8, 0x0100);
    s.v(2048, 1);
    s.v(32, 0x1111);
    s.show(0x100);
    auto bg = s.b.video().source_at(0, 0);
    CHECK(bg.kind == Video::PixelKind::background);
    CHECK(bg.reference == vram_base + 2048 && bg.graphic == vram_base + 32);
    CHECK(bg.pixel == vram_base + 32 && bg.bpp == 4 && bg.palette == 1);
    CHECK(bg.rectifiable() && bg.screen_x == 0 && bg.screen_y == 0);
    s.hide();
    s.pal(257, 992);
    s.v(0x10000, 0x1111);
    s.sprite(0, 0, 0, 0);
    s.show(0x1100);
    auto obj = s.b.video().source_at(0, 0);
    CHECK(obj.kind == Video::PixelKind::object && obj.reference == oam_base + 4);
    CHECK(obj.graphic == vram_base + 0x10000 && obj.palette == 257);
    CHECK(s.pixel() == 992);
    s.identity();
    s.v(0, 0x7c00);
    s.show(0x403);
    auto bitmap = s.b.video().source_at(0, 0);
    CHECK(bitmap.kind == Video::PixelKind::bitmap && bitmap.bpp == 16);
    CHECK(bitmap.pixel == vram_base && bitmap.reference == vram_base);
    s.v(0xa000, 0x0101);
    s.show(0x414);
    bitmap = s.b.video().source_at(1, 0);
    CHECK(bitmap.kind == Video::PixelKind::bitmap && bitmap.bpp == 8);
    CHECK(bitmap.pixel == vram_base + 0xa001 && bitmap.palette == 1);
    auto copy = s.b;
    copy.set_pixel_capture(false);
    copy.advance(280896);
    CHECK(!copy.video().source_at(1, 0).valid());
    CHECK(s.b.video().source_at(1, 0) == bitmap);
    CHECK(!s.b.video().source_at(-1, 0).valid());
    // Affine BG fetches an 8-bit map entry at the actual transformed location.
    Scene affine;
    affine.b.set_pixel_capture(true);
    affine.identity();
    affine.io(12, 0x0200);
    affine.pal(3, 31);
    affine.v(4096, 1);
    affine.v(64, 3);
    affine.show(0x402);
    auto transformed = affine.b.video().source_at(0, 0);
    CHECK(transformed.kind == Video::PixelKind::affine);
    CHECK(transformed.reference == vram_base + 4096 && transformed.graphic == vram_base + 64);
    CHECK(transformed.bpp == 8 && !transformed.rectifiable());
    Scene flipped;
    flipped.b.set_pixel_capture(true);
    flipped.io(8, 0x0100);
    flipped.pal(1, 31);
    flipped.v(2048, 0x0401);
    flipped.v(34, 0x1000);
    flipped.show(0x100);
    auto mirror = flipped.b.video().source_at(0, 0);
    CHECK(mirror.valid() && mirror.u == 7 && mirror.pixel == vram_base + 35);
    CHECK(mirror.flags & 1);
    Scene wide;
    wide.b.set_pixel_capture(true);
    wide.io(8,0x180); wide.pal(3,31);
    wide.v(2048,1); wide.v(64,0x0303); wide.show(0x100);
    auto indexed = wide.b.video().source_at(1,0);
    CHECK(indexed.kind == Video::PixelKind::background && indexed.bpp == 8);
    CHECK(indexed.pixel == vram_base+65 && indexed.palette == 3);
    wide.hide(); wide.pal(257,31); wide.v(0x10000,0x0101);
    wide.sprite(0,0x2000,0,1); wide.show(0x1000);
    auto obj8=wide.b.video().source_at(0,0);
    CHECK(obj8.kind == Video::PixelKind::object && obj8.bpp == 8);
    CHECK(obj8.graphic == vram_base+0x10000 && obj8.palette == 257);
    wide.identity(); wide.v(0xa000,0x1234); wide.show(0x415);
    auto mode5=wide.b.video().source_at(0,0);
    CHECK(mode5.kind == Video::PixelKind::bitmap && mode5.bpp == 16 && mode5.pixel == vram_base+0xa000);
}
void homebrew() {
    auto rom = video_demo();
    Bus b(rom);
    Cpu cpu(b);
    while (b.video().frames() < 2)
        cpu.step();
    for (unsigned i = 0; i < 240 * 160; ++i) {
        unsigned addr = 128 + 2 * i;
        CHECK(b.video().frame()[i] == (rom[addr] | (rom[addr + 1] << 8)));
    }
    CHECK(rgb888(31) == 0xff0000 && rgb888(0x7c00) == 255);
}
} // namespace
int main() {
    try {
        memory();
        bitmap();
        tiles();
        sprites();
        effects();
        scanlines();
        homebrew();
        pixel_provenance();
        widescreen();
        sprite_inspection();
        std::cout << "10 video groups passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
