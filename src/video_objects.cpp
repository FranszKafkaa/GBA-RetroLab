#include "retrolab/video.hpp"
#include "internal/video_detail.hpp"

namespace retro {
using video_detail::palette_index;
using video_detail::read_halfword;
using video_detail::snap_to_mosaic;

namespace {
constexpr int sizes[3][4][2] = {{{8, 8}, {16, 16}, {32, 32}, {64, 64}},
                                {{16, 8}, {32, 8}, {32, 16}, {64, 32}},
                                {{8, 16}, {8, 32}, {16, 32}, {32, 64}}};
}

int Video::object_index(int display, int c, bool indexed_8_bit, int w, int u, int v, PixelSource* source) const {
    int tile = c & 1023;
    if (indexed_8_bit && !(display & 64))
        tile &= ~1;
    int stride = display & 64 ? (w / 8) * (indexed_8_bit ? 2 : 1) : 32;
    tile = (tile + (v / 8) * stride + (u / 8) * (indexed_8_bit ? 2 : 1)) & 1023;
    if ((display & 7) >= 3 && tile < 512)
        return 0;
    int offset = tile * 32 + ((v & 7) * 8 + (u & 7)) / (indexed_8_bit ? 1 : 2);
    int index = palette_index(vram_[0x10000 + (offset & 32767)], u, indexed_8_bit, c >> 12);
    if (source) {
        source->kind = PixelKind::object;
        source->graphic = vram_base + 0x10000 + tile * 32;
        source->pixel = vram_base + 0x10000 + (offset & 32767);
        source->entry = c;
        source->palette = 256 + index;
        source->layer = 4;
        source->bpp = indexed_8_bit ? 8 : 4;
        source->u = u & 7;
        source->v = v & 7;
    }
    return index;
}
Video::PixelSource Video::object_candidate(unsigned id, int x, int y) const {
    if (id >= 128 || !(reg(0) & 0x1000))
        return {};
    int a = read_halfword(oam_, 8 * id), p = read_halfword(oam_, 8 * id + 2);
    int c = read_halfword(oam_, 8 * id + 4);
    if ((a & 0x300) || (a & 4096) || (a >> 14) == 3 || ((a >> 10) & 3) >= 2)
        return {};
    auto [w, h] = sizes[a >> 14][p >> 14];
    int dx = (x - (p & 511)) & 511, dy = (y - (a & 255)) & 255;
    if (dx >= w || dy >= h)
        return {};
    PixelSource source{};
    int u = p & 4096 ? w - 1 - dx : dx;
    int v = p & 8192 ? h - 1 - dy : dy;
    object_index(reg(0), c, a & 8192, w, u, v, &source);
    if (source.valid()) {
        source.reference = oam_base + 8 * id + 4;
        source.screen_x = x - (dx & 7);
        source.screen_y = y - (dy & 7);
        source.flags = ((p >> 12) & 3) | 4;
    }
    return source;
}
// Inspect source tiles before affine transformation, clipping and blending.
int Video::sprite_color(const Sprite& s, int x, int y) const {
    if (x < 0 || y < 0 || x >= s.w || y >= s.h)
        return -1;
    if (!(s.attr & 256)) {
        if (s.position & 4096)
            x = s.w - 1 - x;
        if (s.position & 8192)
            y = s.h - 1 - y;
    }
    int index = object_index(reg(0), s.style, s.attr & 8192, s.w, x, y);
    return index ? (read_halfword(palette_, 512 + 2 * index) & 32767) : -1;
}
std::vector<Video::Sprite> Video::sprites() const {
    std::vector<Sprite> result;
    if (!(reg(0) & 0x1000))
        return result;
    for (int i = 0; i < 128; ++i) {
        int attributes = read_halfword(oam_, 8 * i), position = read_halfword(oam_, 8 * i + 2),
            style = read_halfword(oam_, 8 * i + 4);
        if ((attributes & 0x300) == 0x200 || (attributes >> 14) == 3 ||
            ((attributes >> 10) & 3) >= 2)
            continue;
        auto [w, h] = sizes[attributes >> 14][position >> 14];
        int scale = (attributes & 0x300) == 0x300 ? 2 : 1;
        int left = position & 511, top = attributes & 255;
        if (left >= width && left + w * scale <= 512)
            continue;
        if (top >= height && top + h * scale <= 256)
            continue;
        unsigned tile = style & 1023;
        if ((attributes & 8192) && !(reg(0) & 64))
            tile &= ~1u;
        Sprite sprite{i, w, h, attributes, position, style, tile};
        bool visible_pixel = false;
        for (int y = 0; y < h && !visible_pixel; ++y)
            for (int x = 0; x < w; ++x)
                if (sprite_color(sprite, x, y) >= 0) {
                    visible_pixel = true;
                    break;
                }
        if (visible_pixel)
            result.push_back(sprite);
    }
    return result;
}
void Video::objects(int y, uint16_t display, std::array<Pixel, full>& row,
                    std::array<bool, full>& window) const {
    int pixel_budget = (display & 32) ? 954 : 1210;
    for (int i = 0; i < 1024 && pixel_budget > 0; i += 8) {
        int attributes = read_halfword(oam_, i), position = read_halfword(oam_, i + 2),
            style = read_halfword(oam_, i + 4);
        bool affine = attributes & 256, indexed_8_bit = attributes & 8192;
        int shape = attributes >> 14, object_mode = (attributes >> 10) & 3;
        if (shape == 3 || object_mode == 3 || (!affine && (attributes & 512)))
            continue;
        auto [w, h] = sizes[shape][position >> 14];
        int scale = affine && (attributes & 512) ? 2 : 1, dy = (y - (attributes & 255)) & 255;
        if (dy >= scale * h)
            continue;
        if (affine)
            pixel_budget -= 10;
        if (attributes & 4096)
            dy = snap_to_mosaic(dy, reg(0x4c) >> 12);
        for (int dx = 0; dx < scale * w; ++dx) {
            pixel_budget -= affine ? 2 : 1;
            if (pixel_budget < 0)
                return;
            // The left edge wraps through OBJ coordinate 511.
            int x = (position + dx + margin) & 511;
            if (x >= full)
                continue;
            int tile_x = (attributes & 4096) ? snap_to_mosaic(dx, (reg(0x4c) >> 8) & 15) : dx,
                tile_y = dy;
            if (affine) {
                int base = ((position >> 9) & 31) * 32 + 6;
                auto mat = [&](int n) { return int16_t(read_halfword(oam_, base + 8 * n)); };
                int rx = tile_x - w * scale / 2, ry = tile_y - h * scale / 2;
                tile_x = ((mat(0) * rx + mat(1) * ry) >> 8) + w / 2;
                tile_y = ((mat(2) * rx + mat(3) * ry) >> 8) + h / 2;
                if (tile_x < 0 || tile_y < 0 || tile_x >= w || tile_y >= h)
                    continue;
            } else {
                if (position & 4096)
                    tile_x = w - 1 - tile_x;
                if (position & 8192)
                    tile_y = h - 1 - tile_y;
            }
            PixelSource source{};
            int index = object_index(display, style, indexed_8_bit, w, tile_x, tile_y,
                                     capture_sources_ ? &source : nullptr);
            if (capture_sources_) {
                source.reference = oam_base + i + 4;
                source.screen_x = x - margin - (dx & 7);
                source.screen_y = y - (dy & 7);
                source.flags = ((position >> 12) & 3) |
                               (!affine && !(attributes & 4096) ? 4 : 0);
            }
            if (!index)
                continue;
            if (object_mode == 2) {
                window[x] = true;
                continue;
            }
            int priority = (style >> 10) & 3;
            if (priority < row[x].priority)
                row[x] = {read_halfword(palette_, 512 + 2 * index) & 32767, 4, priority,
                          object_mode == 1, source};
        }
    }
}
} // namespace retro
