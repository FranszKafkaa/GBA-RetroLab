#include "retrolab/core.hpp"
#include <algorithm>
#include <cmath>

namespace retro {
namespace {
int rgb555(int r, int g, int b) {
    return r | (g << 5) | (b << 10);
}
int landscape_pixel(int x, int y) {
    unsigned noise = (x * 71237u + y * 5077u) ^ (y * 37531u + x * 437u);
    int sun_offset_x = x - 151, sun_offset_y = y - 68;
    int pixel = rgb555(3 + y / 4, 3 + y / 9, 12 + y / 7);
    if (y < 47 && noise % 131 == 1)
        pixel = rgb555(29, 25, 24);
    if (sun_offset_x * sun_offset_x + sun_offset_y * sun_offset_y < 33 * 33 &&
        (y < 66 || y % 5 != 0))
        pixel = rgb555(31, 30 - (y - 35) / 4, 16 - (y - 35) / 6);
    for (int i = 0; i < 3; ++i) {
        int h =
            82 + 9 * i +
            int(7 * std::sin(x * .074 + i * 3) + 4 * std::sin(x * .19 + i) + 2 * std::sin(x * .43));
        if (y >= h)
            pixel = rgb555(15 - i * 5, 6 - i * 2, 19 - i * 3);
    }
    if (y >= 103) {
        int d = y - 103;
        pixel = rgb555(10 - d / 7, 6 - d / 14, 19 - d / 6);
        int jitter = int((noise >> 4) % 19) - 9;
        if (std::abs(sun_offset_x + jitter) < (28 - d / 3) && y % 3 != 0)
            pixel = rgb555(31 - d / 4, 19 - d / 4, 14);
        else if (noise % 37 == 0)
            pixel = rgb555(18, 10, 22);
    }
    int ink = rgb555(1, 1, 5);
    if (y > 113 + x / 4 + int(3 * std::sin(x * .24)) || y > 131 + (239 - x) / 3)
        return ink;
    for (int base : {4, 16, 35, 55, 66, 208, 222, 237}) {
        int root = base < 100 ? 122 + base / 4 : 143;
        int t = y - root + 37 + base % 21;
        if (y <= root && t >= 0 && std::abs(x - base) <= t / 6 + (t % 10) / 3)
            return ink;
    }
    return pixel;
}
} // namespace
std::vector<uint8_t> video_demo() {
    // Original ARM cartridge. Configure BG2, copy the complete bitmap by DMA3,
    // then enable Mode 3. The loop keeps the bus and display running.
    std::vector<uint8_t> rom;
    auto append_word = [&](uint32_t w) {
        for (int n = 0; n < 4; ++n)
            rom.push_back(uint8_t(w >> (8 * n)));
    };
    constexpr uint32_t register_values[][2] = {
        {io_base + 0x20, 0x100},     {io_base + 0x24, 0x01000000}, {io_base + 0xd4, rom_base + 128},
        {io_base + 0xd8, vram_base}, {io_base + 0xdc, 0x84004b00}, {io_base, 0x403}};
    for (unsigned i = 0; i < 6; ++i) {
        append_word(0xe59f0000 | (72 - 4 * i));
        append_word(0xe59f1000 | (72 - 4 * i));
        append_word(0xe5801000);
    }
    append_word(0xeafffffe);
    append_word(0);
    for (auto& pair : register_values) {
        append_word(pair[0]);
        append_word(pair[1]);
    }
    for (int y = 0; y < 160; ++y)
        for (int x = 0; x < 240; x += 2)
            append_word(landscape_pixel(x, y) | (landscape_pixel(x + 1, y) << 16));
    return rom;
}
} // namespace retro
