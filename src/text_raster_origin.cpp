#include "retrolab/text_origin.hpp"
#include <algorithm>
#include <array>
#include <map>
#include <set>

namespace retro {
namespace {
// Decode only small, observed ROM resources. This is a read-only probe,
// not a guess at an original string and not a write to the current machine.
std::vector<uint8_t> decode_graphic(const Bus& bus,const DecompressionEvent& e) {
    auto rom=bus.text_region(rom_base);
    size_t pos=e.source&0x1ffffff;
    if(e.source<rom_base||e.source>=0x0e000000||pos+4>rom.size()||
       e.length<512||e.length>4096||e.length%32||rom[pos]!=0x10)return {};
    unsigned size=rom[pos+1]|unsigned(rom[pos+2])<<8|unsigned(rom[pos+3])<<16;
    if(size!=e.length)return {};
    pos+=4;
    std::vector<uint8_t> out;
    out.reserve(size);
    while(out.size()<size) {
        if(pos>=rom.size())return {};
        unsigned flags=rom[pos++];
        for(unsigned bit=128;bit&&out.size()<size;bit>>=1) {
            if(pos>=rom.size())return {};
            if(!(flags&bit)){out.push_back(rom[pos++]);continue;}
            if(pos+1>=rom.size())return {};
            unsigned first=rom[pos++],second=rom[pos++];
            unsigned distance=((first&15)<<8|second)+1;
            if(distance>out.size())return {};
            for(unsigned n=(first>>4)+3;n--&&out.size()<size;)
                out.push_back(out[out.size()-distance]);
        }
    }
    return out;
}
std::vector<uint8_t> tiled_mask(std::span<const uint8_t> data,int columns) {
    unsigned tiles=data.size()/32;
    if(tiles%columns)return {};
    int width=columns*8,height=int(tiles/columns)*8;
    std::array<unsigned,16> frequency{};
    for(auto b:data){++frequency[b&15];++frequency[b>>4];}
    unsigned bg=unsigned(std::max_element(frequency.begin(),frequency.end())-frequency.begin());
    std::vector<uint8_t> mask(width*height);
    for(int y=0;y<height;++y)for(int x=0;x<width;++x) {
        auto packed=data[((y/8)*columns+x/8)*32+(y%8)*4+(x%8)/2];
        mask[y*width+x]=((packed>>(4*(x&1)))&15)!=bg;
    }
    return mask;
}
unsigned compare(std::span<const uint8_t> screen,int sw,int sh,
                 std::span<const uint8_t> asset,int aw,int ah) {
    if(sw>aw||sh>ah||asset.empty())return 0;
    std::vector<std::pair<int,int>> ink;
    for(int y=0;y<sh;++y)for(int x=0;x<sw;++x)
        if(screen[y*sw+x])ink.emplace_back(x,y);
    if(ink.size()<40)return 0;
    unsigned best=0;
    const unsigned sample_count=std::min<size_t>(24,ink.size());
    for(int oy=0;oy<=ah-sh;++oy)for(int ox=0;ox<=aw-sw;++ox) {
        unsigned sample=0;
        for(unsigned i=0;i<sample_count;++i) {
            auto [x,y]=ink[i*ink.size()/sample_count];
            sample+=asset[(oy+y)*aw+ox+x];
        }
        if(sample*4<sample_count*3)continue;
        unsigned both=0,either=0;
        for(int y=0;y<sh;++y)for(int x=0;x<sw;++x) {
            bool a=screen[y*sw+x],b=asset[(oy+y)*aw+ox+x];
            both+=a&&b;either+=a||b;
        }
        if(either)best=std::max(best,both*100/either);
        if(best==100)return best;
    }
    return best;
}
} // namespace

std::optional<RasterTextEvidence> find_pre_rendered_text(const Bus& bus,
    std::span<const DecompressionEvent> events,TextBounds line) {
    if(!line.valid())return {};
    int width=line.right-line.left,height=line.bottom-line.top;
    // A line-wide match is much stronger than matching one common glyph.
    if(width<60||height<7||height>32)return {};
    const auto& frame=bus.video().frame();
    std::map<uint16_t,unsigned> colors;
    for(int y=line.top;y<line.bottom;++y)for(int x=line.left;x<line.right;++x)
        ++colors[frame[y*Video::width+x]];
    auto background=std::max_element(colors.begin(),colors.end(),
        [](const auto& a,const auto& b){return a.second<b.second;});
    if(background==colors.end()||background->second*100<unsigned(width*height)*45)return {};
    std::vector<uint8_t> mask;
    for(int y=line.top;y<line.bottom;++y)for(int x=line.left;x<line.right;++x)
        mask.push_back(frame[y*Video::width+x]!=background->first);
    std::set<uint32_t> tried;
    std::optional<RasterTextEvidence> best;
    for(auto it=events.rbegin();it!=events.rend();++it) {
        if(tried.contains(it->source)||it->length*2u<unsigned(width*height))continue;
        auto decoded=decode_graphic(bus,*it);
        if(decoded.empty())continue;
        tried.insert(it->source);
        for(int columns:{32,30,24,20,16,12,8}) {
            const int aw=columns*8,ah=int(decoded.size()/32/columns)*8;
            if(aw<width||ah<height||ah>64||decoded.size()/32%columns)continue;
            auto asset=tiled_mask(decoded,columns);
            auto score=compare(mask,width,height,asset,aw,ah);
            if(score>=94&&(!best||score>best->match_percent))
                best=RasterTextEvidence{it->source,it->destination,it->length,score};
            if(score==100)return best;
        }
        if(tried.size()>=12)break;
    }
    return best;
}
} // namespace retro
