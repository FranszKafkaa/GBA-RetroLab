#include "internal/panel_paint.hpp"
#include <algorithm>

namespace retro {
using namespace panel_paint;
namespace {
constexpr int left=548,top=152,cellsize=18,edited=790;
constexpr int palette_x=548,palette_y=360,swatch_w=30,swatch_h=12;
uint64_t scanline_cycle(const Bus& bus,int y) {
    return bus.video().frames()?(bus.video().frames()-1)*280896ull+uint64_t(y)*1232+960:0;
}
uint16_t packed(std::array<uint8_t,3> c) {
    return uint16_t(c[0]|(c[1]<<5)|(c[2]<<10));
}
}
void Panel::clear_mod_selection() {
    modTile.reset();modPalette.fill({});modDepth=modColor=modColorCount=0;
}
void Panel::select_mod_resource(const Bus& bus,const Coverage& cov) {
    clear_mod_selection();
    if(!modSession||!resourcePixel.valid()) {modStatus="Select a visible pixel in the game.";return;}
    const auto cutoff=scanline_cycle(bus,resourceY);
    auto resolve=[&](uint32_t address,unsigned count) {
        return raw_rom_offset(bus,cov.provenance(),modSession->original(),address,count,cutoff);
    };
    if(resourcePixel.bpp==16) {
        modColorCount=1;modOriginalColors[0]=uint16_t(bus.peek(resourcePixel.pixel,2));
        modPalette[0]=resolve(resourcePixel.pixel,2);
    } else if(resourcePixel.bpp==4||resourcePixel.bpp==8) {
        modDepth=resourcePixel.bpp;modColorCount=modDepth==4?16:256;
        if(resourcePixel.kind!=Video::PixelKind::bitmap)
            modTile=resolve(resourcePixel.graphic,modDepth==4?32:64);
        unsigned start=resourcePixel.palette&~(modColorCount-1);
        modColor=resourcePixel.palette-start;
        for(unsigned i=0;i<modColorCount;++i) {
            auto address=palette_base+2*(start+i);
            modOriginalColors[i]=uint16_t(bus.peek(address,2));
            modPalette[i]=resolve(address,2);
        }
    }
    auto found=std::count_if(modPalette.begin(),modPalette.end(),[](const auto& off){return off.has_value();});
    modStatus=modTile||found?"Verified literal ROM bytes. Edits stay in the detached copy.":"No editable literal source (compressed, dynamic, or stale).";
}
uint16_t Panel::mod_color(unsigned i,bool original)const {
    if(i>=modColorCount)return 0;
    if(!original&&modSession&&modPalette[i])return packed(modSession->color(*modPalette[i],0));
    return modOriginalColors[i];
}
void Panel::click_mod(int x,int y,const Bus& bus,const Coverage& cov) {
    if(x>=24&&x<504+extra&&y>=48&&y<368) {
        resourceX=(x-24)/2-extra/4;resourceY=(y-48)/2;
        resourcePixel=bus.video().source_at(resourceX,resourceY);select_mod_resource(bus,cov);return;
    }
    x-=extra;
    if(x>=edited&&x<edited+8*cellsize&&y>=top&&y<top+8*cellsize&&modSession&&modTile) {
        auto tile=modSession->tile(*modTile,modDepth);
        tile[((y-top)/cellsize)*8+(x-edited)/cellsize]=uint8_t(modColor);
        modSession->edit_tile(*modTile,modDepth,tile);modChanged=modSession->changed_bytes();modSaved=false;modStatus="Tile edit recorded. U undo / J redo.";return;
    }
    if(x>=palette_x&&x<palette_x+16*swatch_w&&y>=palette_y&&y<palette_y+16*swatch_h) {
        unsigned idx=(y-palette_y)/swatch_h*16+(x-palette_x)/swatch_w;
        if(idx<modColorCount)modColor=idx;
    }
}
bool Panel::mod_key(SDL_Keycode key) {
    if(!modSession)return false;
    try {
        if(key==SDLK_U){modStatus=modSession->undo()?"Undone.":"Nothing to undo.";modChanged=modSession->changed_bytes();modSaved=false;return true;}
        if(key==SDLK_J){modStatus=modSession->redo()?"Redone.":"Nothing to redo.";modChanged=modSession->changed_bytes();modSaved=false;return true;}
        if(key==SDLK_C){modSession->reset();modChanged=0;modSaved=false;modStatus="Restored source bytes. U to undo reset.";return true;}
        if(key==SDLK_L){modImportRequested=true;return true;}
        if(key==SDLK_V){modExportRequested=true;return true;}
        if(key==SDLK_P){modPreviewRequested=true;return true;}
        if(key>=SDLK_1&&key<=SDLK_6) {
            if(modColor>=modColorCount||!modPalette[modColor]){modStatus="Selected color has no verified literal ROM source.";return true;}
            unsigned channel=unsigned(key-SDLK_1)/2;
            auto rgb=modSession->color(*modPalette[modColor],0);
            rgb[channel]=uint8_t(std::clamp(int(rgb[channel])+((key-SDLK_1)%2?1:-1),0,31));
            modSession->edit_color(*modPalette[modColor],0,rgb);modChanged=modSession->changed_bytes();modSaved=false;modStatus="RGB555 color edit recorded.";return true;
        }
    } catch(const std::exception& err){modStatus=err.what();return true;}
    return false;
}
void Panel::import_mod(std::span<const uint8_t> bytes,bool raw_tile) {
    if(!modSession)throw std::runtime_error("Open a ROM first.");
    if(raw_tile) {
        if(!modTile || bytes.size()!=(modDepth==4?32u:64u)) throw std::runtime_error("Select a verified tile and import exactly 32/64 raw bytes.");
        modSession->edit(*modTile,bytes);modStatus="Imported a raw tile into the detached copy.";
    } else {
        // Patches are relative to the current edit image; BPS validates source CRC.
        modSession->import_patch(bytes);modStatus="Imported patch. P starts an isolated playable preview.";
    }
    modChanged=modSession->changed_bytes();modSaved=false;
}
void Panel::draw_mod(SDL_Renderer* r) const {
    box(r,528,48,568,647,surface);
    label(r,left,69,teal,"RETROMOD / DETACHED ROM EDITOR");
    label(r,left,91,muted,"Select a rendered pixel; no game-specific offsets.");
    label(r,left,112,ink,modSession?num(modChanged)+" changed bytes   |   ORIGINAL FILE UNTOUCHED":"No ROM edit session.");
    if(modTile&&modSession) {
        std::array<uint8_t,64> before{};
        auto raw=modSession->original();
        for(unsigned i=0;i<64;++i)before[i]=modDepth==8?raw[*modTile+i]:uint8_t((raw[*modTile+i/2]>>(4*(i%2)))&15);
        auto after=modSession->tile(*modTile,modDepth);
        label(r,left,134,muted,"ORIGINAL TILE");label(r,edited,134,teal,"EDITED TILE / CLICK");
        for(unsigned i=0;i<64;++i) {
            auto paint=[&](int x,uint8_t index,bool orig){box(r,x+int(i%8)*cellsize,top+int(i/8)*cellsize,cellsize-1,cellsize-1,index?rgb888(mod_color(index,orig)):empty);};
            paint(left,before[i],true);paint(edited,after[i],false);
        }
        label(r,left,310,ink,"ROM "+addr(rom_base+uint32_t(*modTile))+"  "+num(modDepth)+"BPP  |  L IMPORT RAW TILE / PATCH");
    } else {
        label(r,left,169,amber,"No verified raw tile selected.");
        label(r,left,193,muted,"Compressed and transformed bytes cannot be edited as raw tiles.");
        label(r,left,217,muted,"Verified colors can still be edited separately.");
    }
    label(r,left,337,teal,"COLOR INDEX / CLICK SWATCH   1/2 R   3/4 G   5/6 B");
    for(unsigned i=0;i<modColorCount;++i) {
        int x=palette_x+int(i%16)*swatch_w,y=palette_y+int(i/16)*swatch_h;
        box(r,x,y,swatch_w-2,swatch_h-1,i==modColor?teal:empty);
        box(r,x+2,y+2,swatch_w-6,swatch_h-4,rgb888(mod_color(i)));
    }
    if(modColorCount) {
        auto c=mod_color(modColor);
        label(r,left,564,ink,"INDEX "+num(modColor)+"  RGB "+num(c&31)+","+num((c>>5)&31)+","+num((c>>10)&31));
        label(r,left,584,modPalette[modColor]?teal:muted,modPalette[modColor]?"ROM "+addr(rom_base+uint32_t(*modPalette[modColor])):"Color read-only: no verified source.");
    }
    label(r,left,615,teal,"P PLAY ISOLATED COPY    V EXPORT BPS    L IMPORT");
    label(r,left,638,muted,"U UNDO   J REDO   C RESET (undoable)");
    label(r,left,662,amber,modStatus.substr(0,65));
    if(modStatus.size()>65)label(r,left,678,amber,modStatus.substr(65,65));
}
}
