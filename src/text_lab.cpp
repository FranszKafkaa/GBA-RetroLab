#include "retrolab/text_lab.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <map>
#include <set>
#include <tuple>

namespace retro {
namespace {
using Source = Video::PixelSource;
using Kind = Video::PixelKind;
using Glyph = std::array<uint8_t, 7>;
// Original compact 5x7 diagnostic lettering, independent of game fonts.
std::optional<Glyph> glyph(char ch) {
    switch (std::toupper(static_cast<unsigned char>(ch))) {
    case 'A': return Glyph{14,17,17,31,17,17,17};
    case 'B': return Glyph{30,17,17,30,17,17,30};
    case 'C': return Glyph{14,17,16,16,16,17,14};
    case 'D': return Glyph{30,17,17,17,17,17,30};
    case 'E': return Glyph{31,16,16,30,16,16,31};
    case 'F': return Glyph{31,16,16,30,16,16,16};
    case 'G': return Glyph{14,17,16,23,17,17,14};
    case 'H': return Glyph{17,17,17,31,17,17,17};
    case 'I': return Glyph{14,4,4,4,4,4,14};
    case 'J': return Glyph{7,2,2,2,18,18,12};
    case 'K': return Glyph{17,18,20,24,20,18,17};
    case 'L': return Glyph{16,16,16,16,16,16,31};
    case 'M': return Glyph{17,27,21,21,17,17,17};
    case 'N': return Glyph{17,25,21,19,17,17,17};
    case 'O': return Glyph{14,17,17,17,17,17,14};
    case 'P': return Glyph{30,17,17,30,16,16,16};
    case 'Q': return Glyph{14,17,17,17,21,18,13};
    case 'R': return Glyph{30,17,17,30,20,18,17};
    case 'S': return Glyph{15,16,16,14,1,1,30};
    case 'T': return Glyph{31,4,4,4,4,4,4};
    case 'U': return Glyph{17,17,17,17,17,17,14};
    case 'V': return Glyph{17,17,17,17,17,10,4};
    case 'W': return Glyph{17,17,17,21,21,21,10};
    case 'X': return Glyph{17,17,10,4,10,17,17};
    case 'Y': return Glyph{17,17,10,4,4,4,4};
    case 'Z': return Glyph{31,1,2,4,8,16,31};
    case '0': return Glyph{14,17,19,21,25,17,14};
    case '1': return Glyph{4,12,4,4,4,4,14};
    case '2': return Glyph{14,17,1,2,4,8,31};
    case '3': return Glyph{30,1,1,14,1,1,30};
    case '4': return Glyph{2,6,10,18,31,2,2};
    case '5': return Glyph{31,16,16,30,1,1,30};
    case '6': return Glyph{14,16,16,30,17,17,14};
    case '7': return Glyph{31,1,2,4,8,8,8};
    case '8': return Glyph{14,17,17,14,17,17,14};
    case '9': return Glyph{14,17,17,15,1,1,14};
    case ' ': return Glyph{};
    case '.': return Glyph{0,0,0,0,0,0,4};
    case ',': return Glyph{0,0,0,0,0,4,8};
    case '!': return Glyph{4,4,4,4,4,0,4};
    case '?': return Glyph{14,17,1,2,4,0,4};
    case '-': return Glyph{0,0,0,31,0,0,0};
    case ':': return Glyph{0,4,4,0,4,4,0};
    case '/': return Glyph{1,2,2,4,8,8,16};
    case '&': return Glyph{12,18,20,8,21,18,13};
    case '+': return Glyph{0,4,4,31,4,4,0};
    case '\'': return Glyph{4,4,8,0,0,0,0};
    default: return std::nullopt;
    }
}
bool tiled(const Source& source) {
    return source.valid() && source.kind != Kind::bitmap && (source.bpp == 4 || source.bpp == 8);
}
bool compatible(const Source& anchor, const Source& hit, int sx, int sy) {
    return hit.kind == anchor.kind && hit.layer == anchor.layer && hit.bpp == anchor.bpp &&
           hit.rectifiable() && hit.screen_x == sx && hit.screen_y == sy &&
           (anchor.bpp != 4 || anchor.palette / 16 == hit.palette / 16);
}
bool fresh(const Bus& bus, const Source& source) {
    if (source.kind == Kind::bitmap)
        return true;
    return bus.peek(source.reference, source.kind == Kind::affine ? 1 : 2) == source.entry;
}
bool physical_address(uint32_t a) {
    return !(a & 1) && ((a >= vram_base && a < vram_base + 0x18000) ||
                        (a >= oam_base && a < oam_base + 1024));
}
} // namespace

bool TextLab::select(const Bus& bus, int px, int py) {
    pending.clear();
    cells.clear();
    length = 1;
    x = px; y = py;
    selected_frame = bus.video().frames();
    focus = bus.video().source_at(x, y);
    if (!focus.valid()) {
        status = "No visible data here. Click a visible opaque pixel.";
        return false;
    }
    cells.push_back(focus);
    status = "Select more cells with [ ]. Enter edits graphics; V edits value.";
    return true;
}
bool TextLab::resize(const Bus& bus, unsigned count) {
    if (!focus.valid() || !count || count > 30)
        return false;
    if (selected_frame != bus.video().frames()) {
        status = "Frame advanced; select the current text again.";
        return false;
    }
    if (focus.kind == Kind::bitmap) {
        int sx = (x / 8) * 8, sy = (y / 8) * 8;
        if (sx + int(count) * 8 > Video::width || sy + 8 > Video::height) {
            status = "Bitmap selection exceeds the screen.";
            return false;
        }
        std::vector<Source> next;
        for (unsigned n = 0; n < count; ++n) {
            auto hit = bus.video().source_at(sx + n * 8, sy);
            if (hit.kind != Kind::bitmap || hit.layer != focus.layer || hit.bpp != focus.bpp) {
                status = "Bitmap row is obscured by another layer.";
                return false;
            }
            next.push_back(hit);
        }
        cells = std::move(next); length = count; pending.clear();
        status = "Selected " + std::to_string(length) + " bitmap cells.";
        return true;
    }
    if (!tiled(focus) || !focus.rectifiable())
        return false;
    std::vector<Source> next{focus};
    for (unsigned n = 1; n < count; ++n) {
        int sx = focus.screen_x + 8 * int(n), sy = focus.screen_y;
        if (sx >= Video::width) {
            status = "End of visible row.";
            return false;
        }
        Source chosen{};
        for (int v = 0; v < 8 && !chosen.valid(); ++v)
            for (int u = 0; u < 8; ++u) {
                auto hit = bus.video().source_at(sx + u, sy + v);
                if (compatible(focus, hit, sx, sy)) {
                    chosen = hit;
                    break;
                }
            }
        // If an intervening tile is transparent, resolve the same current
        // background or OBJ, without claiming it was the winning pixel.
        if (!chosen.valid()) {
            auto hit = bus.video().candidate_at(next.back(), sx + 4, sy + 4);
            if (hit.kind == focus.kind && hit.layer == focus.layer && hit.bpp == focus.bpp &&
                hit.rectifiable() && hit.screen_x == sx && hit.screen_y == sy)
                chosen = hit;
        }
        if (!chosen.valid()) {
            status = "Cannot resolve next tile. Choose a different region.";
            return false;
        }
        next.push_back(chosen);
    }
    pending.clear();
    cells = std::move(next);
    length = count;
    status = "Selected " + std::to_string(length) + " cells.";
    return true;
}
bool TextLab::prepare_text(const Bus& bus, std::string_view text) {
    pending.clear();
    shared_uses = 0;
    if (selected_frame != bus.video().frames()) {
        status = "Frame advanced; select the current text again.";
        return false;
    }
    if ((!tiled(focus) && focus.kind != Kind::bitmap) || cells.empty() || text.size() > cells.size()) {
        status = "Text must fit the selected tile cells.";
        return false;
    }
    if (focus.kind == Kind::bitmap) {
        // Use recorded source pixels rather than assuming a linear
        // framebuffer: affine mappings can duplicate or skip addresses.
        const int sx = (x / 8) * 8, sy = (y / 8) * 8;
        std::map<uint32_t, unsigned> values;
        std::map<unsigned, unsigned> frequency;
        auto pixel_value = [&](const Source& s) {
            return bus.peek(s.pixel, s.bpp == 16 ? 2 : 1);
        };
        unsigned fg = pixel_value(focus), bg = 0;
        for (int py = 0; py < 8; ++py)
            for (unsigned px = 0; px < length * 8; ++px) {
                auto s = bus.video().source_at(sx + px, sy + py);
                if (s.kind != Kind::bitmap || s.layer != focus.layer || s.bpp != focus.bpp) {
                    status = "Selection overlaps another layer or leaves bitmap.";
                    return false;
                }
                ++frequency[pixel_value(s)];
            }
        unsigned highest = 0;
        for (auto [value, count] : frequency)
            if (value != fg && count > highest) { bg = value; highest = count; }
        for (unsigned n = 0; n < length; ++n) {
            auto shape = glyph(n < text.size() ? text[n] : ' ');
            if (!shape) { status = "Unsupported character; use ASCII."; return false; }
            for (int v = 0; v < 8; ++v)
                for (int u = 0; u < 8; ++u) {
                    const auto s = bus.video().source_at(sx + n*8 + u, sy + v);
                    bool on = v < 7 && u >= 1 && u <= 5 && ((*shape)[v] & (1 << (5-u)));
                    unsigned value = on ? fg : bg;
                    auto [it, inserted] = values.emplace(s.pixel, value);
                    if (!inserted && it->second != value) {
                        status = "Transformed bitmap aliases would need conflicting pixels.";
                        return false;
                    }
                }
        }
        std::map<uint32_t, Patch> words;
        for (auto [address, value] : values) {
            uint32_t aligned = address & ~1u;
            if (!physical_address(aligned))
                return false;
            auto before = uint16_t(bus.peek(aligned, 2));
            auto [it, inserted] = words.emplace(aligned, Patch{aligned,before,before});
            if (focus.bpp == 16)
                it->second.after = value;
            else {
                unsigned shift = (address & 1) * 8;
                it->second.after = (it->second.after & ~(255u << shift)) | (value << shift);
            }
        }
        for (int py=0; py<Video::height; ++py)
            for (int px=0; px<Video::width; ++px) {
                if (py>=sy && py<sy+8 && px>=sx && px<sx+int(length)*8) continue;
                auto s = bus.video().source_at(px,py);
                if (s.kind==Kind::bitmap && values.contains(s.pixel)) ++shared_uses;
            }
        for (auto [_, p] : words)
            if (p.before != p.after) pending.push_back(p);
        status = pending.empty() ? "No change." : "Bitmap preview ready; Enter to apply.";
        return !pending.empty();
    }
    std::map<uint32_t, Patch> patch;
    int fg = focus.palette % (focus.bpp == 4 ? 16 : 256);
    if (!fg) fg = 1;
    for (unsigned n = 0; n < cells.size(); ++n) {
        const auto &cell = cells[n];
        auto shape = glyph(n < text.size() ? text[n] : ' ');
        if (!shape || !fresh(bus, cell)) {
            status = shape ? "Tile reference changed; select again." : "Unsupported character. Use ASCII letters/numbers.";
            return false;
        }
        unsigned bytes = cell.bpp == 4 ? 32 : 64;
        if (cell.graphic < vram_base || cell.graphic + bytes > vram_base + 0x18000) {
            status = "Tile crosses physical VRAM boundary.";
            return false;
        }
        std::array<unsigned, 256> use{};
        for (unsigned i = 0; i < bytes; ++i) {
            auto b = bus.peek(cell.graphic + i, 1);
            if (cell.bpp == 4) {
                ++use[b & 15]; ++use[b >> 4];
            } else ++use[b];
        }
        // Prefer the most frequent non-foreground color, including zero.
        unsigned bg = 0;
        for (unsigned c = 0; c < use.size(); ++c)
            if (c != unsigned(fg) && use[c] > use[bg])
                bg = c;
        if (bg == unsigned(fg))
            bg = 0;
        std::array<uint8_t, 64> data{};
        for (unsigned v = 0; v < 8; ++v)
            for (unsigned u = 0; u < 8; ++u) {
                bool on = v < 7 && u >= 1 && u <= 5 && ((*shape)[v] & (1 << (5 - u)));
                unsigned c = on ? unsigned(fg) : bg;
                unsigned tu = cell.flags & 1 ? 7 - u : u;
                unsigned tv = cell.flags & 2 ? 7 - v : v;
                unsigned index = tv * 8 + tu;
                if (cell.bpp == 4) data[index / 2] |= uint8_t(c << (4 * (index & 1)));
                else data[index] = uint8_t(c);
            }
        for (unsigned i = 0; i < bytes; i += 2) {
            unsigned address = cell.graphic + i;
            Patch p{address, uint16_t(bus.peek(address, 2)), uint16_t(data[i] | (data[i+1] << 8))};
            auto [it, inserted] = patch.emplace(address, p);
            if (!inserted && it->second.after != p.after) {
                status = "Shared graphic would need two different letters; select fewer tiles.";
                return false;
            }
        }
    }
    std::set<std::tuple<uint32_t, uint32_t, int, int>> others;
    for (int py = 0; py < Video::height; ++py)
        for (int px = 0; px < Video::width; ++px) {
            auto s = bus.video().source_at(px, py);
            if (!s.valid() || !patch.contains(s.graphic))
                continue;
            bool selected = std::any_of(cells.begin(), cells.end(), [&](const Source& c) {
                return c.reference == s.reference && c.graphic == s.graphic &&
                       c.screen_x == s.screen_x && c.screen_y == s.screen_y;
            });
            if (!selected) others.emplace(s.reference, s.graphic, s.screen_x, s.screen_y);
        }
    shared_uses = others.size();
    for (auto &[_, p] : patch)
        if (p.before != p.after)
            pending.push_back(p);
    status = pending.empty() ? "No change." :
        "Preview ready. Enter applies; shared graphics: " + std::to_string(shared_uses);
    return !pending.empty();
}
bool TextLab::prepare_value(const Bus& bus, unsigned value) {
    pending.clear();
    if (!focus.valid() || selected_frame != bus.video().frames() || !fresh(bus, focus)) {
        status = "Select a current source first.";
        return false;
    }
    uint32_t address = focus.reference & ~1u;
    if (!physical_address(address))
        return false;
    uint16_t before = bus.peek(address, 2), after{};
    if (focus.kind == Kind::background || focus.kind == Kind::object) {
        if (value > 1023) { status = "Tile ID must be 000-3FF."; return false; }
        after = (before & 0xfc00) | value;
    } else if (focus.bpp == 16) {
        if (value > 0x7fff) { status = "RGB555 value must be 0000-7FFF."; return false; }
        after = value;
    } else {
        if (value > 255) { status = "Byte value must be 00-FF."; return false; }
        unsigned shift = (focus.reference & 1) * 8;
        after = (before & ~(255u << shift)) | (value << shift);
    }
    shared_uses = 0;
    if (before == after) { status = "No change."; return false; }
    pending.push_back({address, before, after});
    status = "Preview ready. Enter applies the memory change.";
    return true;
}
bool TextLab::apply(Bus& bus) {
    if (pending.empty())
        return false;
    if (selected_frame != bus.video().frames()) {
        pending.clear();
        status = "Frame advanced; preview discarded.";
        return false;
    }
    for (auto p : pending)
        if (!physical_address(p.address) || bus.peek(p.address, 2) != p.before) {
            status = "Preview is stale; game changed memory. Select again.";
            pending.clear();
            return false;
        }
    for (auto p : pending)
        bus.patch_video_halfword(p.address, p.after);
    undo = std::move(pending);
    pending.clear();
    status = "Patched live video memory. U undoes; N/Space verifies next frame.";
    return true;
}
bool TextLab::revert(Bus& bus) {
    if (undo.empty()) { status = "Nothing to undo."; return false; }
    for (auto p : undo)
        if (bus.peek(p.address, 2) != p.after) {
            status = "Game already changed edited memory; undo refused.";
            return false;
        }
    for (auto p : undo)
        bus.patch_video_halfword(p.address, p.before);
    undo.clear();
    pending.clear();
    status = "Undo restored the previous video memory.";
    return true;
}
} // namespace retro
