#include "retrolab/text_lab.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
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
    word_bounds.reset();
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
bool TextLab::select_word(const Bus& bus, TextBounds bounds, int px, int py) {
    if (!select(bus, px, py) || !bounds.valid() || !bounds.contains(px,py))
        return false;
    const auto anchor=focus;
    auto matches=[&](const Source& hit) {
        return hit.valid() && hit.kind==anchor.kind && hit.layer==anchor.layer &&
            hit.bpp==anchor.bpp && (hit.kind==Kind::bitmap ||
                (hit.rectifiable() && (hit.bpp!=4 || (hit.entry>>12)==(anchor.entry>>12))));
    };
    if (!matches(anchor)) {
        status="Recognized word uses transformed graphics; use pixel inspection.";
        return false;
    }
    // A proportional word can span several neighboring OAM descriptors.
    // Resolve their transparent pixels from every observed matching object,
    // not only the one on which the pointer landed.
    std::vector<Source> objects;
    if(anchor.kind==Kind::object)
        for(int y=bounds.top;y<bounds.bottom;++y) for(int x=bounds.left;x<bounds.right;++x) {
            auto hit=bus.video().source_at(x,y);
            if(matches(hit) && std::none_of(objects.begin(),objects.end(),[&](auto s){return s.reference==hit.reference;}))
                objects.push_back(hit);
        }
    std::vector<Source> region;
    for (int sy=bounds.top;sy<bounds.bottom;++sy)
        for (int sx=bounds.left;sx<bounds.right;++sx) {
            auto hit=bus.video().source_at(sx,sy);
            if (!matches(hit)) {
                hit=bus.video().candidate_at(anchor,sx,sy);
                if(anchor.kind==Kind::object && !matches(hit)) {
                    for(auto object:objects) {
                        auto candidate=bus.video().candidate_at(object,sx,sy);
                        if(matches(candidate)) {hit=candidate;break;}
                    }
                }
            }
            if (!matches(hit) || (hit.kind!=Kind::bitmap &&
                 (sx<hit.screen_x || sx>=hit.screen_x+8 || sy<hit.screen_y || sy>=hit.screen_y+8))) {
                status="Word crosses incompatible layers or tile palettes; use manual cells.";
                return false;
            }
            if (hit.kind==Kind::bitmap) continue;
            auto same=[&](const Source& cell) {
                return cell.screen_x==hit.screen_x && cell.screen_y==hit.screen_y;
            };
            auto existing=std::find_if(region.begin(),region.end(),same);
            if (existing==region.end()) region.push_back(hit);
            else if (existing->reference!=hit.reference || existing->graphic!=hit.graphic) {
                status="Word crosses overlapping tile references; use manual cells.";
                return false;
            }
        }
    cells=anchor.kind==Kind::bitmap ? std::vector<Source>{anchor} : std::move(region);
    word_bounds=bounds;
    status="Whole word selected. Enter edits; preview before applying.";
    return true;
}

bool TextLab::select_recognized_word(const Bus& bus,TextBounds bounds,int px,int py) {
    if(!bounds.valid() || !bounds.contains(px,py)) return false;
    // OCR boxes include gaps. Prefer contrasting repeated ink pixels inside
    // the box rather than a pointer that happened to land on the backdrop.
    const auto& frame=bus.video().frame();
    auto luminance=[](unsigned c){return 3*int(c&31)+6*int((c>>5)&31)+int((c>>10)&31);};
    std::vector<int> levels;
    std::map<unsigned,unsigned> counts;
    for(int y=bounds.top;y<bounds.bottom;++y) for(int x=bounds.left;x<bounds.right;++x) {
        auto c=frame[y*Video::width+x]; levels.push_back(luminance(c)); ++counts[c];
    }
    // OCR boxes can be tight enough that ink fills most of the interior.
    // Estimate the background using the surrounding ring instead; the
    // interior median can otherwise mistake white letters for the background.
    std::vector<int> border;
    for(int y=std::max(0,bounds.top-2); y<std::min(Video::height,bounds.bottom+2); ++y)
        for(int x=std::max(0,bounds.left-2); x<std::min(Video::width,bounds.right+2); ++x)
            if(!bounds.contains(x,y)) border.push_back(luminance(frame[y*Video::width+x]));
    if(!border.empty()) levels=std::move(border);
    auto mid=levels.begin()+levels.size()/2;
    std::nth_element(levels.begin(),mid,levels.end());
    int best=bus.video().source_at(px,py).valid()?0:-1, ax=px, ay=py;
    for(int y=bounds.top;y<bounds.bottom;++y) for(int x=bounds.left;x<bounds.right;++x) {
        auto c=frame[y*Video::width+x];
        auto src=bus.video().source_at(x,y);
        if(!src.valid()) continue;
        int score=std::abs(luminance(c)-*mid)*int(std::min(8u,counts[c]));
        if(score>best) {best=score;ax=x;ay=y;}
    }
    return select_word(bus,bounds,ax,ay);
}

bool TextLab::prepare_word(const Bus& bus, std::string_view text) {
    pending.clear();
    shared_uses=0;
    if (!word_bounds || selected_frame!=bus.video().frames()) {
        status="Select a current word first."; return false;
    }
    auto bounds=*word_bounds;
    const int width=bounds.right-bounds.left, height=bounds.bottom-bounds.top;
    int font_width=text.empty()?0:int(text.size())*6-1;
    if (text.size()>30 || font_width>width || (!text.empty() && height<7)) {
        status="Replacement does not fit the selected word rectangle."; return false;
    }
    std::vector<Glyph> letters;
    for (auto ch:text) {
        auto shape=glyph(ch);
        if (!shape) { status="Unsupported replacement character; use ASCII."; return false; }
        letters.push_back(*shape);
    }
    // Fit the same original font inside the recognized word, not whole tiles.
    const int scale_x=font_width ? std::max(1,width/font_width) : 1;
    const int scale_y=std::max(1,height/7);
    auto ink_at=[&](int x,int y) {
        int u=(x-bounds.left)/scale_x, v=(y-bounds.top)/scale_y;
        size_t n=size_t(u/6);
        return n<letters.size() && v<7 && u%6<5 && (letters[n][v] & (1<<(4-u%6)));
    };
    std::map<uint32_t,Patch> patch;
    std::map<std::pair<uint32_t,unsigned>,unsigned> assigned;
    auto set_pixel=[&](uint32_t address,unsigned shift,unsigned mask,unsigned value) {
        auto key=std::pair(address,shift);
        auto [prev,unique]=assigned.emplace(key,value);
        if (!unique && prev->second!=value) return false;
        uint32_t aligned=address&~1u;
        if (!physical_address(aligned)) return false;
        auto before=uint16_t(bus.peek(aligned,2));
        auto [it,inserted]=patch.try_emplace(aligned,Patch{aligned,before,before});
        shift+=(address&1)*8;
        it->second.after=uint16_t((it->second.after&~(mask<<shift))|(value<<shift));
        return true;
    };
    const bool bitmap=focus.kind==Kind::bitmap;
    if (bitmap) {
        unsigned fg=bus.peek(focus.pixel,focus.bpp==16?2:1);
        std::map<unsigned,unsigned> colors;
        for (int y=bounds.top;y<bounds.bottom;++y) for(int x=bounds.left;x<bounds.right;++x) {
            auto h=bus.video().source_at(x,y);
            if(h.kind!=Kind::bitmap || h.layer!=focus.layer || h.bpp!=focus.bpp) {
                status="Bitmap word overlaps another layer."; return false;
            }
            ++colors[bus.peek(h.pixel,h.bpp==16?2:1)];
        }
        unsigned bg=0, count=0;
        for(auto [color,n]:colors) if(color!=fg && n>count) { bg=color; count=n; }
        for (int y=bounds.top;y<bounds.bottom;++y) for(int x=bounds.left;x<bounds.right;++x) {
            auto h=bus.video().source_at(x,y);
            if(!set_pixel(h.pixel,0,h.bpp==16?65535:255,ink_at(x,y)?fg:bg)) {
                status="Bitmap transformation aliases different pixels."; return false;
            }
        }
    } else {
        unsigned fg=focus.palette%(focus.bpp==4?16:256);
        if(!fg) fg=1;
        for(const auto& cell:cells) {
            if(!fresh(bus,cell) || !cell.rectifiable()) {status="Word tile changed. Select again.";return false;}
            unsigned bytes=cell.bpp==4?32:64;
            std::array<unsigned,256> frequency{};
            for(unsigned i=0;i<bytes;++i) {
                unsigned v=bus.peek(cell.graphic+i,1);
                if(cell.bpp==4) {++frequency[v&15];++frequency[v>>4];}
                else ++frequency[v];
            }
            unsigned bg=0, count=0;
            for(unsigned i=0;i<frequency.size();++i) if(i!=fg && frequency[i]>count) {bg=i;count=frequency[i];}
            for(int dy=0;dy<8;++dy) for(int dx=0;dx<8;++dx) {
                int x=cell.screen_x+dx,y=cell.screen_y+dy;
                if(!bounds.contains(x,y)) continue;
                unsigned u=cell.flags&1?7-dx:dx,v=cell.flags&2?7-dy:dy,index=v*8+u;
                unsigned addr=cell.graphic+index/(cell.bpp==4?2:1);
                unsigned shift=cell.bpp==4?4*(index&1):0;
                if(!set_pixel(addr,shift,cell.bpp==4?15:255,ink_at(x,y)?fg:bg)) {
                    status="Word pixels alias shared graphics; use isolated edit.";return false;
                }
            }
        }
    }
    for(int y=0;y<Video::height;++y) for(int x=0;x<Video::width;++x) {
        if(bounds.contains(x,y)) continue;
        auto hit=bus.video().source_at(x,y);
        if(!hit.valid()) continue;
        if(bitmap && assigned.contains({hit.pixel,0})) {
            status="Bitmap word aliases pixels outside selection."; return false;
        }
        if(!bitmap && patch.contains(hit.pixel&~1u)) ++shared_uses;
    }
    for(auto [_,p]:patch) if(p.before!=p.after) pending.push_back(p);
    status=pending.empty()?"No change.":"Word preview ready; Enter applies.";
    return !pending.empty();
}

bool TextLab::resize(const Bus& bus, unsigned count) {
    if (word_bounds && !select(bus,x,y)) return false;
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
    if (word_bounds) return prepare_word(bus,text);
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
