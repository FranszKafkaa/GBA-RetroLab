#include "internal/panel_paint.hpp"
#include <algorithm>

namespace retro {
using namespace panel_paint;
namespace {
const char* kind_name(ResourceTransferKind kind) {
    switch(kind) {
        case ResourceTransferKind::dma:return "DMA";
        case ResourceTransferKind::bios_copy:return "BIOS COPY";
        case ResourceTransferKind::bios_fill:return "BIOS FILL";
        case ResourceTransferKind::lz77:return "LZ77 DECOMPRESS";
        case ResourceTransferKind::cpu_copy:return "CPU LDR/STR COPY";
    }
    return "UNKNOWN";
}
const char* region(uint32_t a) {
    if(a>=rom_base&&a<0x0e000000)return "ROM";
    switch(a>>24) {
        case 2:return "EWRAM";case 3:return "IWRAM";case 5:return "PALETTE";
        case 6:return "VRAM";case 7:return "OAM";default:return "OTHER";
    }
}
uint64_t draw_cycle(const Bus& bus,int y) {
    return bus.video().frames()?(bus.video().frames()-1)*280896ull+uint64_t(y)*1232+960:0;
}
}
uint32_t Panel::resource_address() const {
    if(!resourcePixel.valid()) return 0;
    if(resourcePart==0) return resourcePixel.pixel+(resourcePixel.bpp==16?resourceByte:0);
    if(resourcePart==1) return resourcePixel.reference+((resourcePixel.kind==Video::PixelKind::affine||
        (resourcePixel.kind==Video::PixelKind::bitmap&&resourcePixel.bpp==8))?0:resourceByte);
    return resourcePixel.bpp==16?0:palette_base+2*resourcePixel.palette+resourceByte;
}
void Panel::click_resource(int x,int y,const Bus& bus,const Coverage& cov) {
    if(x>=24&&x<504+extra&&y>=48&&y<368) {
        resourceX=(x-24)/2-extra/4;resourceY=(y-48)/2;
        resourcePixel=bus.video().source_at(resourceX,resourceY);
        resourcePart=resourceByte=resourceNode=0;return;
    }
    x-=extra;
    if(x<548||x>=1076) return;
    if(y>=140&&y<186) {
        resourcePart=std::min(2,(x-548)/176);resourceByte=resourceNode=0;return;
    }
    if(y>=232&&y<232+5*60) {
        auto path=cov.provenance().at(resource_address());
        if(path.cycle>=draw_cycle(bus,resourceY) && path.cycle)return;
        unsigned j=(y-232)/60;
        if(j>=path.count)return;
        resourceNode=j;
        uint32_t a=path.addresses[j];
        if(a>=rom_base && a-rom_base<cov.size()) {
            cell=(a-rom_base)/cov.stride();selection=page=0;
            auto matches=cov.matches(cell);
            selection=unsigned(matches.size());
            for(unsigned i=0;i<matches.size();++i) {
                const auto& row=cov.row(matches[i]);
                if(a-rom_base>=row.start&&a-rom_base<row.end){selection=i;break;}
            }
            ramOpen=false;resourceOpen=false;reset_preview();source=Source::rom;
            if(selection<matches.size())page=(a-rom_base-std::max(cell*cov.stride(),cov.row(matches[selection]).start))/64;
            else page=(a-rom_base-cell*cov.stride())/64;
        }
    }
}
void Panel::draw_resource(SDL_Renderer* r,const Bus& bus,const Coverage& cov) {
    box(r,528,48,568,647,surface);
    label(r,548,67,teal,"RESOURCE LAB / OBSERVED BYTE LINEAGE");
    label(r,548,89,muted,"Select a pixel in the original 240x160 screen.");
    if(!resourcePixel.valid()){
        label(r,548,125,amber,"No rendered resource selected.");
        return;
    }
    label(r,548,111,ink,"PIXEL ("+num(resourceX)+","+num(resourceY)+")  "+num(resourcePixel.bpp)+" BPP  LAYER "+num(resourcePixel.layer));
    for(unsigned n=0;n<3;++n) {
        int x=548+176*n;box(r,x,140,172,46,n==resourcePart?active:empty);
        uint32_t a=n==0?resourcePixel.pixel:n==1?resourcePixel.reference:
                   resourcePixel.bpp==16?0:palette_base+2*resourcePixel.palette;
        label(r,x+7,149,n==resourcePart?teal:muted,std::array{"PIXEL DATA","MAP / OAM","PALETTE"}[n]);
        label(r,x+7,168,ink,a?addr(a):"N/A");
    }
    uint32_t address=resource_address();
    if(!address){label(r,548,207,amber,"RGB bitmap has no palette entry.");return;}
    auto path=cov.provenance().at(address);
    label(r,548,205,ink,"BYTE "+addr(address)+"   J NEXT BYTE");
    if(path.cycle>=draw_cycle(bus,resourceY) && path.cycle) {
        label(r,548,252,amber,"Memory changed after this scanline was rendered.");
        label(r,548,275,muted,"Advance one frame to inspect current resource.");return;
    }
    if(!path.count) {
        label(r,548,252,amber,"UNKNOWN ORIGIN / no supported transfer observed.");
        label(r,548,275,muted,"Trace must run before the resource is loaded.");
        return;
    }
    for(unsigned n=0;n<path.count;++n) {
        int y=232+int(n)*60;
        box(r,548,y,528,54,n==resourceNode?active:empty);
        uint32_t a=path.addresses[n];
        label(r,560,y+8,teal,std::string(region(a))+"  "+addr(a));
        label(r,820,y+8,ink,n?kind_name(path.kinds[n-1]):path.truncated?"EARLIER EDGES LOST":"SOURCE");
        try {label(r,560,y+29,muted,"CURRENT BYTE  "+hex(bus.peek(a,1)).substr(8));}
        catch(const std::runtime_error&) {}
        if(a>=rom_base&&a-rom_base<cov.size())label(r,820,y+29,blue,"CLICK TO VIEW ROM");
    }
    label(r,548,552,muted,"LAST TRANSFER PC "+addr(path.pc)+"  CYCLE "+num(path.cycle));
    label(r,548,577,teal,"PPU -> selected pixel (top visible layer)");
    label(r,548,608,muted,"LZ77 points to compressed block, not a literal byte.");
    label(r,548,630,muted,"A RAM source without earlier evidence is not a ROM match.");
    label(r,548,652,muted,"Other blend layers and transformed CPU data may be unknown.");
}
} // namespace retro
