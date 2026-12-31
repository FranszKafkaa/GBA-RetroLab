#include "internal/panel.hpp"
#include "internal/panel_paint.hpp"
#include <algorithm>

namespace retro {
using namespace panel_paint;

void Panel::draw_coverage(SDL_Renderer* r, const Bus& bus, const Coverage& cov,
                          std::span<const Video::Sprite> sprites) {
    auto text = [&](int x, int y, int c, const std::string& s) { label(r, x, y, c, s); };
    box(r, 528, 48, 568, 206, surface);
    text(552, 66, ink, "ROM COVERAGE");
    text(754, 66, muted, num(cov.observed()) + " / " + num(cov.size()) + " BYTES OBSERVED");
    text(552, 86, muted, "CLICK A BLOCK   /   " + num(cov.stride()) + " BYTES EACH");
    for (unsigned i = 0; i < Coverage::cells && i * cov.stride() < cov.size(); ++i) {
        auto b = cov.block(i);
        int x = map_x + i % 64 * 8, y = map_y + i / 64 * 12;
        if (i == cell) {
            box(r, x - 1, y - 1, 9, 12, ink);
            box(r, x + 2, y - 4, 3, 3, ink);
        }
        box(r, x, y, 7, 10, empty);
        unsigned capacity = std::min(cov.stride(), cov.size() - i * cov.stride());
        if (b.seen)
            box(r, x, y, 7, b.seen == capacity ? 10 : 6, tint(b.bits));
        if (i == cell)
            box(r, x + 1, y + 2, 5, 6, 0x0c1421);
    }
    text(552, 216, blue, "CODE");
    text(616, 216, amber, "READ");
    text(680, 216, teal, "DMA");
    text(736, 216, pink, "MIXED");
    text(803, 216, muted, "GRAY = UNKNOWN / PARTIAL");
    if (cov.truncated())
        text(552, 235, pink, "DETAIL LIMIT REACHED   /   COVERAGE STILL ACTIVE");
    unsigned start = cell * cov.stride(), end = std::min(start + cov.stride(), cov.size());
    auto list = cov.matches(cell);
    text(536, 264, ink, addr(rom_base + start) + " - " + addr(rom_base + end - 1));
    text(748, 264, muted, num(end - start - cov.block(cell).seen) + " UNKNOWN");
    text(918, 264, teal,
         "[ ]  " + num(list.empty() ? 0 : selection + 1) + " / " + num(list.size()));
    for (unsigned idx = selection / 4 * 4; idx < list.size() && idx < selection / 4 * 4 + 4;
         ++idx) {
        auto& a = cov.row(list[idx]);
        int y = rows_y + idx % 4 * 20;
        if (idx == selection)
            box(r, 538, y, 550, 19, active);
        text(552, y + 5, tint(a.kind),
             a.channel >= 0             ? "DMA" + num(a.channel)
             : a.kind == Coverage::code ? "CODE"
                                        : "READ");
        text(610, y + 5, ink, addr(rom_base + a.start) + "-" + addr(rom_base + a.end - 1));
        text(766, y + 5, muted, a.destination ? "TO " + addr(a.destination) : "PC " + addr(a.pc));
        text(904, y + 5, muted, num(a.end - a.start) + " B");
        text(1000, y + 5, teal, "OBSERVED");
    }
    if (list.empty())
        text(552, rows_y + 10, muted,
             cov.block(cell).seen ? "DETAIL UNAVAILABLE" : "UNKNOWN   /   NO ACCESS OBSERVED");
    unsigned blockStart = start;
    if (selection < list.size()) {
        auto& a = cov.row(list[selection]);
        start = a.start;
        end = a.end;
        text(552, 375, muted,
             ("CYCLES " + num(a.first) + " - " + num(a.last) + "    ACCESSES " + num(a.hits) +
              "    PC " + addr(a.pc))
                 .substr(0, 66));
    }
    box(r, 528, 398, 568, 297, surface);
    const Association* selected = selection < list.size() ? &cov.row(list[selection]) : nullptr;
    bool code = selected && selected->kind == Coverage::code;
    gallery = source == Source::sprites ||
              (source == Source::automatic &&
               (code || (selected && end - start < 32) || (!selected && !cov.observed())));
    spriteCount = sprites.size();
    if (sprite >= spriteCount) {
        sprite = 0;
        zoom = false;
    }
    box(r, 544, 406, 248, 24, active);
    if (gallery) {
        text(552, 414, teal, "M  VRAM / SPRITES");
        text(716, 414, ink, num(spriteCount ? sprite + 1 : 0) + "/" + num(spriteCount));
    } else {
        text(552, 414, teal,
             "M  ROM / " + std::string(std::array{"RGB555", "INDEX8", "4BPP TILES",
                                                  "8BPP TILES"}[unsigned(preview.format)]));
    }
    text(810, 415, ink, "ROM BYTES    PGUP / PGDN");
    unsigned offset = std::min(end, std::max(blockStart, start) + page * 64);
    for (unsigned line = 0; line < 8 && offset + line * 8 < end; ++line) {
        unsigned at = offset + line * 8;
        text(810, 440 + line * 19, muted, addr(rom_base + at));
        for (unsigned j = 0; j < 8 && at + j < end; ++j) {
            unsigned a = at + j;
            text(887 + 24 * j, 440 + line * 19,
                 a >= blockStart && a < blockStart + cov.stride() ? teal : ink,
                 hex(bus.peek(rom_base + a, 1)).substr(8));
        }
    }
    box(r, 548, 438, 240, 160, 0x0c1421);
    unsigned bank = preview.bank;
    bool object = preview.object;
    if (gallery) {
        object = true;
        if (code) {
            text(810, 591, blue, selected->width == 2 ? "THUMB CODE" : "ARM CODE");
            text(810, 606, ink, assembly(bus, rom_base + start, selected->width).substr(0, 33));
        } else if (selected)
            text(810, 604, muted, num(end - start) + " ROM BYTES");
        if (sprites.empty()) {
            text(584, 492, ink, "NO ACTIVE SPRITES");
            text(564, 517, muted, "SPACE  RUN   /   N  FRAME");
            text(564, 540, muted, "M  VIEW SELECTED ROM DATA");
            text(548, 612, amber, "LIVE VRAM  /  NO ROM LINK ASSUMED");
        } else {
            const auto& focus = sprites[sprite];
            bank = (focus.attr & 8192) ? 0 : focus.style >> 12;
            unsigned first = zoom ? sprite : (sprite / 6) * 6;
            unsigned count = zoom ? 1 : 6;
            for (unsigned n = 0; n < count && first + n < spriteCount; ++n) {
                const auto& s = sprites[first + n];
                int w = zoom ? 240 : 80, h = zoom ? 160 : 80;
                int left = 548 + (n % 3) * 80, top = 438 + (n / 3) * 80;
                int scale = std::min((w - 4) / s.w, (h - 4) / s.h);
                box(r, left, top, w - 1, h - 1, first + n == sprite ? active : 0x202e41);
                int ox = left + (w - scale * s.w) / 2, oy = top + (h - scale * s.h) / 2;
                for (int y = 0; y < s.h; ++y)
                    for (int x = 0; x < s.w; ++x) {
                        int pixel = bus.video().sprite_color(s, x, y);
                        if (pixel >= 0)
                            box(r, ox + x * scale, oy + y * scale, scale, scale, rgb888(pixel));
                    }
                if (!zoom)
                    text(left + 3, top + 3, ink, num(s.id));
            }
            text(548, 612, teal,
                 zoom ? "CLICK GRID    , .  PREV/NEXT" : "CLICK ZOOM    , .  PREV/NEXT");
            text(810, 636, teal,
                 "OAM #" + num(focus.id) + "   " + num(focus.w) + "x" + num(focus.h) +
                     ((focus.attr & 8192) ? "   8BPP" : "   4BPP"));
            text(810, 658, ink, "VRAM " + addr(vram_base + 0x10000 + 32 * focus.tile));
            text(810, 676, muted, "LIVE DATA / NOT A ROM MATCH");
        }
    } else {
        if (code || (selected && end - start < 32)) {
            text(562, 474, amber, code ? "EXECUTABLE CODE" : "SHORT DATA RANGE");
            text(562, 496, ink, num(end - start) + " BYTES");
            if (code)
                text(562, 518, ink, assembly(bus, rom_base + start, selected->width).substr(0, 27));
            text(562, 558, teal, "M  VIEW LIVE SPRITES");
        } else if (selected) {
            unsigned span = preview.width() * preview.height();
            if (preview.format == Format::rgb)
                span *= 2;
            if (preview.format == Format::tile4)
                span /= 2;
            unsigned imageStart = start + (offset - start) / span * span;
            bool tiled = preview.format == Format::tile4 || preview.format == Format::tile8;
            unsigned bytes = std::min(span, end - imageStart);
            unsigned w = preview.width(), h = preview.height();
            if (tiled) {
                unsigned tiles = (bytes * 256 + span - 1) / span;
                w = std::min(16u, tiles) * 8;
                h = ((tiles + 15) / 16) * 8;
            } else {
                unsigned pixels = preview.format == Format::rgb ? (bytes + 1) / 2 : bytes;
                w = std::min(240u, pixels);
                h = (pixels + 239) / 240;
            }
            unsigned scale = std::min(240 / w, 160 / h);
            for (unsigned y = 0; y < h; ++y)
                for (unsigned x = 0; x < w; ++x) {
                    int c = preview.pixel(bus, imageStart, end, x, y);
                    if (c >= 0)
                        box(r, 548 + (240 - w * scale) / 2 + x * scale,
                            438 + (160 - h * scale) / 2 + y * scale, scale, scale, rgb888(c));
                }
        } else
            text(560, 513, muted, "NO RESOURCE  /  M  SPRITES");
        text(548, 612, amber, "V  FORMAT   /   M  LIVE SPRITES");
        text(810, 636, muted, "CURRENT OAM   /   TILE BASES");
        std::string objects;
        if (selection < list.size()) {
            auto& a = cov.row(list[selection]);
            unsigned display = bus.peek(io_base, 2);
            for (unsigned n = 0; (display & 0x1000) && n < 128 && objects.size() < 25; ++n) {
                auto obj = oam_base + n * 8;
                unsigned attr = bus.peek(obj, 2);
                if ((attr & 0x300) == 0x200 || (attr & 0xc00) == 0xc00 || (attr >> 14) == 3)
                    continue;
                unsigned tileId = bus.peek(obj + 4, 2) & 1023;
                if ((display & 7) >= 3 && tileId < 512)
                    continue;
                if ((attr & 8192) && !(display & 64))
                    tileId &= ~1u;
                unsigned tile = vram_base + 0x10000 + tileId * 32;
                if (a.destination && tile >= a.destination &&
                    tile - a.destination < a.end - a.start)
                    objects += "#" + num(n) + " ";
            }
        }
        text(810, 660, ink, objects.empty() ? "NO BASE MATCH" : objects);
    }
    text(548, 636, muted,
         std::string(gallery ? "LIVE  " : "J  ") + (object ? "OBJ" : "BG") + " PALETTE    " +
             (gallery ? "" : "P  ") + "BANK " + num(bank));
    for (unsigned i = 0; i < 16; ++i) {
        unsigned a = palette_base + (object ? 512 : 0) + bank * 32 + i * 2;
        box(r, 548 + i * 15, 655, 14, 20, rgb888(bus.peek(a, 2)));
    }
}

} // namespace retro
