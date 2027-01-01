#include "retrolab/video.hpp"
#include "internal/video_detail.hpp"
#include <algorithm>
#include <stdexcept>

namespace retro {
using video_detail::palette_index;
using video_detail::read_halfword;
using video_detail::snap_to_mosaic;

namespace {
bool inside(int p, int bounds) {
    int lo = bounds >> 8, hi = bounds & 255;
    return lo <= hi ? p >= lo && p < hi : p >= lo || p < hi;
}
} // namespace
uint32_t rgb888(uint16_t color) {
    auto expand = [](int x) { return ((x & 31) * 255 + 15) / 31; };
    return (expand(color) << 16) | (expand(color >> 5) << 8) | expand(color >> 10);
}
std::span<uint8_t> Video::memory(uint32_t a) {
    if (a < vram_base)
        return std::span(palette_).subspan(a & 1023);
    if (a >= oam_base)
        return std::span(oam_).subspan(a & 1023);
    unsigned offset = a & 0x1ffff;
    return std::span(vram_).subspan(offset >= 0x18000 ? offset - 0x8000 : offset);
}
std::span<const uint8_t> Video::memory(uint32_t a) const {
    return const_cast<Video*>(this)->memory(a);
}
void Video::set_reg(unsigned off, uint16_t value) {
    regs_[off / 2] = value;
    if ((off >= 0x28 && off <= 0x2e) || (off >= 0x38 && off <= 0x3e)) {
        unsigned base = off & ~3u;
        uint32_t bits = reg(base) | (uint32_t(reg(base + 2)) << 16);
        origin_[((off - 0x28) / 16) * 2 + ((off >> 2) & 1)] = int32_t(bits << 4) >> 4;
    }
}
void Video::set_pixel_capture(bool enabled) {
    if (capture_sources_ == enabled)
        return;
    capture_sources_ = enabled;
    source_front_.reset();
    source_back_.reset();
}
Video::PixelSource Video::source_at(int x, int y) const {
    if (!source_front_ || x < 0 || x >= width || y < 0 || y >= height)
        return {};
    return (*source_front_)[y * width + x];
}
void Video::finish_source_frame() {
    if (capture_sources_)
        source_front_.swap(source_back_);
}
Video::PixelSource Video::candidate_at(const PixelSource& anchor, int x, int y) const {
    if (x < 0 || x >= width || y < 0 || y >= height)
        return {};
    if (anchor.kind == PixelKind::object && anchor.reference >= oam_base + 4)
        return object_candidate((anchor.reference - oam_base - 4) / 8, x, y);
    unsigned mode = reg(0) & 7;
    PixelSource source{};
    if (anchor.kind == PixelKind::background && anchor.layer < 4 &&
        (mode == 0 || (mode == 1 && anchor.layer < 2)) &&
        (reg(0) & (0x100u << anchor.layer)))
        background(anchor.layer, x, y, mode, &source);
    return source;
}
Video::Frame Video::preview_frame() const {
    Video copy = *this;
    copy.set_pixel_capture(false);
    for (int y = 0; y < height; ++y)
        copy.draw(y, reg(0));
    return copy.back_;
}
// Text backgrounds use map entries; affine/bitmap modes transform coordinates first.
int Video::background(int bg, int x, int y, int mode, PixelSource* source) const {
    int screen_x = x, screen_y = y;
    int control = reg(8 + 2 * bg), size = control >> 14;
    int screen_base = ((control >> 8) & 31) * 2048, character_base = ((control >> 2) & 3) * 16384;
    bool mosaic = control & 64;
    if (mosaic)
        x = snap_to_mosaic(x, reg(0x4c) & 15);
    int color_index = 0;
    if (mode == 0 || (mode == 1 && bg < 2)) {
        if (mosaic)
            y = snap_to_mosaic(y, (reg(0x4c) >> 4) & 15);
        x = (x + reg(0x10 + bg * 4)) & ((size & 1) ? 511 : 255);
        y = (y + reg(0x12 + bg * 4)) & ((size & 2) ? 511 : 255);
        int block = (x >> 8) + (y >> 8) * (1 + (size & 1));
        int map_offset = (screen_base + block * 2048 + ((y >> 3) & 31) * 64 +
                          ((x >> 3) & 31) * 2) & 65535;
        int map_entry = read_halfword(vram_, map_offset);
        int origin_x = screen_x - (x & 7), origin_y = screen_y - (y & 7);
        if (map_entry & 1024)
            x ^= 7;
        if (map_entry & 2048)
            y ^= 7;
        bool indexed_8_bit = control & 128;
        int offset = character_base + (map_entry & 1023) * (indexed_8_bit ? 64 : 32) +
                     ((y & 7) * 8 + (x & 7)) / (indexed_8_bit ? 1 : 2);
        color_index = palette_index(vram_[offset & 65535], x, indexed_8_bit, map_entry >> 12);
        if (source) {
            source->kind = PixelKind::background;
            source->reference = vram_base + map_offset;
            source->graphic = vram_base + ((character_base + (map_entry & 1023) *
                              (indexed_8_bit ? 64 : 32)) & 65535);
            source->pixel = vram_base + (offset & 65535);
            source->entry = map_entry;
            source->palette = color_index;
            source->screen_x = origin_x;
            source->screen_y = origin_y;
            source->layer = bg;
            source->bpp = indexed_8_bit ? 8 : 4;
            source->u = x & 7;
            source->v = y & 7;
            source->flags = ((map_entry >> 10) & 3) | (mosaic ? 0 : 4);
        }
    } else {
        int base = 0x20 + (bg - 2) * 16;
        int row = mosaic ? y - snap_to_mosaic(y, (reg(0x4c) >> 4) & 15) : 0;
        auto coord = [&](int axis) {
            int step = int16_t(reg(base + 4 * axis)), delta = int16_t(reg(base + 4 * axis + 2));
            return (origin_[(bg - 2) * 2 + axis] + step * x - delta * row) >> 8;
        };
        int u = coord(0), v = coord(1);
        if (mode >= 3) {
            int w = mode == 5 ? 160 : 240, h = mode == 5 ? 128 : 160;
            if (u < 0 || v < 0 || u >= w || v >= h)
                return -1;
            int page = mode != 3 && (reg(0) & 16) ? 0xa000 : 0;
            int pos = v * w + u;
            unsigned offset = page + pos * (mode == 4 ? 1 : 2);
            if (source) {
                source->kind = PixelKind::bitmap;
                source->reference = source->graphic = source->pixel = vram_base + offset;
                source->bpp = mode == 4 ? 8 : 16;
                source->layer = bg;
                source->screen_x = screen_x;
                source->screen_y = screen_y;
                source->palette = mode == 4 ? vram_[offset] : 0;
            }
            if (mode != 4)
                return read_halfword(vram_, offset) & 32767;
            color_index = vram_[offset];
        } else {
            int side = 128 << size;
            if (!(control & 8192) && (u < 0 || v < 0 || u >= side || v >= side))
                return -1;
            u &= side - 1;
            v &= side - 1;
            int map_offset = (screen_base + (v / 8) * (side / 8) + u / 8) & 65535;
            int tile = vram_[map_offset];
            int tile_offset = (character_base + tile * 64) & 65535;
            int offset = (tile_offset + (v & 7) * 8 + (u & 7)) & 65535;
            color_index = vram_[offset];
            if (source) {
                source->kind = PixelKind::affine;
                source->reference = vram_base + map_offset;
                source->graphic = vram_base + tile_offset;
                source->pixel = vram_base + offset;
                source->entry = tile;
                source->palette = color_index;
                source->layer = bg;
                source->bpp = 8;
                source->u = u & 7;
                source->v = v & 7;
            }
        }
    }
    return color_index ? read_halfword(palette_, 2 * color_index) & 32767 : -1;
}
int Video::effect(Pixel top, Pixel below) const {
    int control = reg(0x50), mode = (control >> 6) & 3;
    bool first = control & (1 << top.layer), second = control & (256 << below.layer);
    bool blend = second && below.color >= 0 && (top.semi || (first && mode == 1));
    if (!blend && (!first || mode < 2))
        return top.color;
    int ca = std::min(16, reg(0x52) & 31), cb = std::min(16, (reg(0x52) >> 8) & 31);
    int intensity = std::min(16, reg(0x54) & 31), result = 0;
    for (int shift : {0, 5, 10}) {
        int a = (top.color >> shift) & 31, b = (below.color >> shift) & 31;
        if (blend)
            a = std::min(31, (a * ca + b * cb) / 16);
        else if (mode == 2)
            a += (31 - a) * intensity / 16;
        else
            a -= a * intensity / 16;
        result |= a << shift;
    }
    return result;
}
void Video::copy_row(int y, Aspect aspect, std::span<uint16_t> out) const {
    int count = columns(aspect), extra = (count - width) / 2;
    if (y < 0 || y >= height || out.size() < unsigned(count))
        throw std::out_of_range("Video row");
    auto mid = sides_.begin() + (2 * y + 1) * margin;
    std::copy_n(mid - extra, extra, out.begin());
    std::copy_n(front_.begin() + y * width, width, out.begin() + extra);
    std::copy_n(mid, extra, out.begin() + extra + width);
}
// Compose the first and second visible layers before applying color effects.
void Video::draw(int y, uint16_t display) {
    regs_[0] = display;
    if (!y)
        for (unsigned off : {0x28, 0x2c, 0x38, 0x3c})
            set_reg(off, reg(off));
    int mode = display & 7;
    auto dest = back_.begin() + y * width;
    auto side = next_sides_.begin() + 2 * y * margin;
    if (capture_sources_ && (!source_back_ || source_back_.use_count() != 1))
        source_back_ = source_back_ ? std::make_shared<SourceFrame>(*source_back_)
                                   : std::make_shared<SourceFrame>();
    auto* source_row = capture_sources_ ? source_back_->data() + y * width : nullptr;
    if ((display & 128) || mode > 5) {
        std::fill_n(dest, width, 0x7fff);
        std::fill_n(side, 2 * margin, 0x7fff);
        if (source_row)
            std::fill_n(source_row, width, PixelSource{});
    } else {
        std::array<Pixel, full> obj{};
        std::array<bool, full> window{};
        if (display & 0x1000)
            objects(y, display, obj, window);
        constexpr int layers[]{15, 7, 12, 4, 4, 4};
        // AA2E uses the offscreen map as scratch space in its menus.
        // Identify the layouts by BG registers, independent of elapsed frames.
        const bool world = advance2_ && mode == 0 && reg(8) == 0xd041 && reg(14) == 0xdc44;
        const bool fixedMenu = advance2_ && mode == 0 &&
                               (reg(10) == 0x2e01 || (reg(8) == 0x3002 && reg(10) == 0x5101));
        for (int col = 0; col < full; ++col) {
            int x = col - margin;
            bool outside = x < 0 || x >= width;
            if (outside && fixedMenu) {
                side[x < 0 ? col : col - width] = 0;
                continue;
            }
            int mask = 63;
            if (display & 0xe000) {
                mask = reg(0x4a) >> ((display & 0x8000) && window[col] ? 8 : 0);
                for (int n = 1; n >= 0; --n)
                    if ((display & (0x2000 << n)) &&
                        inside(std::clamp(x, 0, width - 1), reg(0x40 + n * 2)) &&
                        inside(y, reg(0x44 + n * 2)))
                        mask = reg(0x48) >> (8 * n);
            }
            if (outside && world)
                mask &= ~8; // BG3 holds the HUD.
            Pixel top{read_halfword(palette_, 0) & 32767, 5, 4}, below;
            PixelSource transparent_bitmap{};
            if ((mask & 16) && obj[col].color >= 0) {
                below = top;
                top = obj[col];
            }
            for (int bg = 0; bg < 4; ++bg) {
                if (!(mask & layers[mode] & (display >> 8) & (1 << bg)))
                    continue;
                Pixel pixel{};
                pixel.color = background(bg, x, y, mode, source_row && !outside ? &pixel.source : nullptr);
                pixel.layer = bg;
                pixel.priority = reg(8 + bg * 2) & 3;
                if (pixel.color < 0) {
                    if (pixel.source.kind == PixelKind::bitmap)
                        transparent_bitmap = pixel.source;
                    continue;
                }
                if (pixel.priority < top.priority) {
                    below = top;
                    top = pixel;
                } else if (below.color < 0 || pixel.priority < below.priority)
                    below = pixel;
            }
            auto value = (mask & 32) ? effect(top, below) : top.color;
            if (x < 0)
                side[col] = value;
            else if (x >= width)
                side[col - width] = value;
            else {
                dest[x] = value;
                if (source_row)
                    source_row[x] = top.source.valid() ? top.source :
                        (top.layer == 5 ? transparent_bitmap : PixelSource{});
            }
        }
    }
    // The map changes scroll and layer enables mid-frame. Mask the complete
    // side buffers on the final line instead of leaving bands of stale tiles.
    if (y == height - 1 && advance2_ && reg(8) == 0xd041 && reg(14) == 0xdc44 &&
        (display & 0xf07) == 0xe00 && reg(16) == 0xfff8)
        next_sides_.fill(0);
    for (int i = 0; i < 4; ++i) {
        int delta = int16_t(reg(0x22 + (i / 2) * 16 + (i % 2) * 4));
        origin_[i] = int32_t(uint32_t(origin_[i] + delta) << 4) >> 4;
    }
}
} // namespace retro
