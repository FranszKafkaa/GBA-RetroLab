#include "retrolab/text_lab.hpp"
#include <algorithm>
#include <array>
#include <map>
#include <set>

namespace retro {
namespace {
using Source = Video::PixelSource;
using Kind = Video::PixelKind;
constexpr unsigned blocks = 0x18000 / 32;
constexpr unsigned sizes[3][4][2] = {
    {{8,8},{16,16},{32,32},{64,64}},
    {{16,8},{32,8},{32,16},{64,32}},
    {{8,16},{8,32},{16,32},{32,64}}
};

struct ObjectLayout {
    unsigned base{}, columns{}, rows{}, units{}, stride{};
};
ObjectLayout object_layout(const Bus& bus, unsigned id) {
    unsigned a = bus.peek(oam_base + 8*id, 2);
    unsigned p = bus.peek(oam_base + 8*id + 2, 2);
    unsigned c = bus.peek(oam_base + 8*id + 4, 2);
    unsigned display = bus.peek(io_base,2);
    if ((a >> 14) == 3 || (a & 0x300) == 0x200 || ((a >> 10) & 3) == 3)
        return {};
    auto& size = sizes[a >> 14][p >> 14];
    unsigned units = a & 8192 ? 2 : 1, base = c & 1023;
    if (units == 2 && !(display & 64))
        base &= ~1u;
    return {base, size[0]/8, size[1]/8, units,
            display & 64 ? (size[0]/8)*units : 32};
}

// Conservatively reserve currently referenced map/character tiles and every
// active OBJ (including offscreen objects). Prefer all-zero unreferenced
// blocks. If only nonblank unreferenced VRAM is available, the preview must
// disclose borrowed data and retain its original contents for undo.
class ScratchTiles {
    const Bus& bus_;
    std::array<bool, blocks> used_{};
    bool borrowed_nonblank_{};
    void mark_bg(unsigned offset, unsigned bytes) {
        for (unsigned n=0; n<bytes; n+=32)
            used_[((offset+n)&0xffff)/32] = true;
    }
    bool available(unsigned offset, unsigned bytes, bool blank_only) const {
        if ((offset & 31) || offset + bytes > 0x18000)
            return false;
        for (unsigned i=0; i<bytes; i+=32)
            if (used_[(offset+i)/32]) return false;
        if (blank_only)
            for (unsigned i=0; i<bytes; i+=2)
                if (bus_.peek(vram_base+offset+i,2)) return false;
        return true;
    }
    void reserve(unsigned offset, unsigned bytes) {
        for (unsigned n=0; n<bytes; n+=32)
            used_[(offset+n)/32]=true;
    }
  public:
    explicit ScratchTiles(const Bus& bus):bus_(bus) {
        unsigned display=bus.peek(io_base,2), mode=display&7;
        if (mode>=3) reserve(0,0x14000);
        else for (unsigned bg=0; bg<4; ++bg) {
            if (!(display & (0x100u<<bg))) continue;
            bool regular=mode==0 || (mode==1 && bg<2);
            bool affine=(mode==1 && bg==2) || (mode==2 && bg>=2);
            if (!regular && !affine) continue;
            unsigned cnt=bus.peek(io_base+8+2*bg,2), size=cnt>>14;
            unsigned base=((cnt>>8)&31)*2048, chars=((cnt>>2)&3)*16384;
            if (regular) {
                unsigned bytes=cnt&128?64:32;
                unsigned map_bytes=2048*(1+(size&1))*(1+((size>>1)&1));
                mark_bg(base,map_bytes);
                for (unsigned i=0;i<map_bytes;i+=2) {
                    unsigned tile=bus.peek(vram_base+((base+i)&65535),2)&1023;
                    mark_bg(chars+tile*bytes,bytes);
                }
            } else {
                unsigned side=16u<<size, map_bytes=side*side;
                mark_bg(base,map_bytes);
                for (unsigned i=0;i<map_bytes;++i) {
                    unsigned tile=bus.peek(vram_base+((base+i)&65535),1);
                    mark_bg(chars+tile*64,64);
                }
            }
        }
        // Even when OBJ rendering is disabled, protect active descriptors.
        for (unsigned id=0;id<128;++id) {
            auto l=object_layout(bus,id);
            for (unsigned r=0;r<l.rows;++r)
                for (unsigned c=0;c<l.columns*l.units;++c)
                    used_[0x800+((l.base+r*l.stride+c)&1023)]=true;
        }
    }
    std::optional<unsigned> bg_tile(unsigned chars,unsigned bytes,unsigned limit) {
        for (bool blank_only : {true,false})
            for (unsigned tile=0;tile<limit;++tile) {
                unsigned off=(chars+tile*bytes)&65535;
                if (available(off,bytes,blank_only)) {
                    borrowed_nonblank_ |= !blank_only;
                    reserve(off,bytes);
                    return tile;
                }
            }
        return {};
    }
    std::optional<unsigned> object(ObjectLayout l) {
        unsigned min=(bus_.peek(io_base,2)&7)>=3?512:0;
        for (bool blank_only : {true,false})
            for (unsigned base=min;base<1024;base+=l.units) {
                if (base+l.stride*(l.rows-1)+l.columns*l.units>1024) break;
                bool ok=true;
                for (unsigned r=0;r<l.rows && ok;++r)
                    ok=available(0x10000+(base+r*l.stride)*32,l.columns*l.units*32,blank_only);
                if (!ok) continue;
                borrowed_nonblank_ |= !blank_only;
                for (unsigned r=0;r<l.rows;++r)
                    reserve(0x10000+(base+r*l.stride)*32,l.columns*l.units*32);
                return base;
            }
        return {};
    }
    bool borrowed_nonblank() const { return borrowed_nonblank_; }
};
bool visible_replacement(const Bus& bus,TextBounds bounds,std::string_view text) {
    if(text.find_first_not_of(' ')==std::string_view::npos) return true; // explicit erasure
    auto frame=bus.video().preview_frame();
    auto first=frame[bounds.top*Video::width+bounds.left];
    for(int y=bounds.top;y<bounds.bottom;++y) for(int x=bounds.left;x<bounds.right;++x)
        if(frame[y*Video::width+x]!=first) return true;
    return false;
}
} // namespace

bool TextLab::prepare_isolated_text(const Bus& bus, std::string_view text) {
    pending.clear();
    shared_uses=0;
    if (focus.kind == Kind::bitmap) {
        if(!prepare_text(bus,text)) return false;
        if(word_bounds) {
            auto scratch=std::make_unique<Bus>(bus);
            for(auto p:pending) scratch->patch_video_halfword(p.address,p.after);
            if(!visible_replacement(*scratch,*word_bounds,text)) {
                pending.clear();status="Replacement is invisible. Choose another source.";return false;
            }
        }
        return true;
    }
    if (!focus.valid() || cells.empty() || (!word_bounds && text.size()>cells.size()) ||
        selected_frame!=bus.video().frames()) {
        status="Select current text cells first; replacement must fit.";
        return false;
    }
    ScratchTiles allocator(bus);
    auto scratch=std::make_unique<Bus>(bus);
    scratch->set_trace(nullptr);
    scratch->set_pixel_capture(false);
    TextLab draft=*this;
    std::set<uint32_t> touched;
    auto write_word=[&](uint32_t address,uint16_t value) {
        touched.insert(address);
        scratch->patch_video_halfword(address,value);
    };
    auto copy_tile=[&](uint32_t from,uint32_t to,unsigned bytes) {
        for (unsigned i=0;i<bytes;i+=2)
            write_word(to+i,bus.peek(from+i,2));
    };
    std::map<uint32_t,std::pair<unsigned,unsigned>> object_bases;
    std::map<uint32_t,Source> background_cells;
    for (auto& cell:draft.cells) {
        if (cell.kind == Kind::object) {
            unsigned id=(cell.reference-oam_base-4)/8;
            if (id>=128 || bus.peek(cell.reference,2)!=cell.entry) {
                status="OBJ changed. Select again."; return false;
            }
            auto [it,inserted]=object_bases.try_emplace(cell.reference);
            auto l=object_layout(bus,id);
            if (!l.rows) return false;
            if (inserted) {
                auto base=allocator.object(l);
                if (!base) { status="No unreferenced OBJ tiles. S edits shared graphics."; return false; }
                it->second={l.base,*base};
                for (unsigned r=0;r<l.rows;++r)
                    for (unsigned c=0;c<l.columns*l.units;++c) {
                        auto from=(l.base+r*l.stride+c)&1023;
                        auto to=*base+r*l.stride+c;
                        copy_tile(vram_base+0x10000+from*32,vram_base+0x10000+to*32,32);
                    }
                write_word(cell.reference,(cell.entry&0xfc00)|*base);
            }
            unsigned delta=((cell.graphic-vram_base-0x10000)/32 + 1024-it->second.first)&1023;
            cell.graphic=vram_base+0x10000+(it->second.second+delta)*32;
            cell.entry=(cell.entry&0xfc00)|it->second.second;
        } else if (cell.kind == Kind::background || cell.kind == Kind::affine) {
            bool affine=cell.kind==Kind::affine;
            unsigned mask=affine?255:1023, bytes=cell.bpp==4?32:64;
            if (bus.peek(cell.reference,affine?1:2)!=cell.entry) {
                status="BG tilemap changed. Select again."; return false;
            }
            auto [it, inserted]=background_cells.try_emplace(cell.reference);
            if (inserted) {
                unsigned chars=(cell.graphic-vram_base+65536-((cell.entry&mask)*bytes&65535))&65535;
                auto tile=allocator.bg_tile(chars,bytes,mask+1);
                if (!tile) { status="No unreferenced BG tiles. S edits shared graphics."; return false; }
                unsigned new_graphic=vram_base+((chars+*tile*bytes)&65535);
                copy_tile(cell.graphic,new_graphic,bytes);
                uint32_t address=cell.reference&~1u;
                unsigned entry=(cell.entry&~mask)|*tile;
                if (affine) {
                    unsigned shift=(cell.reference&1)*8;
                    write_word(address,(scratch->peek(address,2)&~(255u<<shift))|(*tile<<shift));
                } else write_word(address,entry);
                it->second=cell;
                it->second.graphic=new_graphic;
                it->second.entry=entry;
            }
            cell.graphic=it->second.graphic;
            cell.entry=it->second.entry;
        } else {
            status="No editable tile reference.";
            return false;
        }
        cell.pixel=cell.graphic+(cell.v*8+cell.u)/(cell.bpp==4?2:1);
    }
    auto palette=draft.focus.palette;
    draft.focus=draft.cells.front();
    if (draft.word_bounds) draft.focus.palette=palette;
    if (!draft.prepare_text(*scratch,text)) { status=draft.status; return false; }
    for (auto p:draft.pending) touched.insert(p.address);
    if (!draft.apply(*scratch)) { status=draft.status; return false; }
    if(word_bounds && !visible_replacement(*scratch,*word_bounds,text)) {
        status="Replacement is invisible. Choose another source.";
        return false;
    }
    for (auto address:touched) {
        uint16_t before=bus.peek(address,2), after=scratch->peek(address,2);
        if (before!=after)
            pending.push_back({address,before,after});
    }
    status=allocator.borrowed_nonblank() ?
        "Isolated preview: borrows nonblank inactive VRAM. Undo before resuming if needed. Enter applies." :
        "Isolated preview: borrowed blank tiles and repointed references. Enter applies.";
    return !pending.empty();
}
} // namespace retro
