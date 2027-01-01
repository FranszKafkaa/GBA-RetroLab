#include "retrolab/mod.hpp"
#include <algorithm>
#include <stdexcept>

namespace retro {
namespace {
std::size_t tile_length(unsigned bpp) {
    if(bpp==4)return 32;
    if(bpp==8)return 64;
    throw std::runtime_error("GBA tile depth must be 4 or 8 bpp");
}
std::size_t color_offset(std::size_t size,std::size_t offset,unsigned index) {
    if(index>=256||offset>size||2u*index+2>size-offset)
        throw std::runtime_error("Palette entry outside ROM");
    return offset+2u*index;
}
}
std::array<uint8_t,64> ModSession::tile(std::size_t offset,unsigned bpp)const {
    const auto length=tile_length(bpp);
    if(offset>image_.size()||length>image_.size()-offset)throw std::runtime_error("Tile outside ROM");
    std::array<uint8_t,64> pixels{};
    for(unsigned i=0;i<pixels.size();++i)
        pixels[i]=bpp==8?image_[offset+i]:uint8_t((image_[offset+i/2]>>(4*(i%2)))&15);
    return pixels;
}
bool ModSession::edit_tile(std::size_t offset,unsigned bpp,std::span<const uint8_t,64> pixels) {
    auto length=tile_length(bpp);
    if(bpp==4&&std::any_of(pixels.begin(),pixels.end(),[](auto p){return p>15;}))
        throw std::runtime_error("4bpp tile indices must be 0..15");
    std::array<uint8_t,64> encoded{};
    for(unsigned i=0;i<pixels.size();++i) {
        if(bpp==8)encoded[i]=pixels[i];
        else encoded[i/2]|=uint8_t(pixels[i]<<(4*(i%2)));
    }
    return edit(offset,std::span(encoded).first(length));
}
std::array<uint8_t,3> ModSession::color(std::size_t offset,unsigned index)const {
    auto p=color_offset(image_.size(),offset,index);
    auto rgb=unsigned(image_[p])|(unsigned(image_[p+1])<<8);
    return {uint8_t(rgb&31),uint8_t((rgb>>5)&31),uint8_t((rgb>>10)&31)};
}
bool ModSession::edit_color(std::size_t offset,unsigned index,std::array<uint8_t,3> rgb) {
    auto p=color_offset(image_.size(),offset,index);
    if(std::any_of(rgb.begin(),rgb.end(),[](auto n){return n>31;}))
        throw std::runtime_error("RGB555 channels must be 0..31");
    // Keep the unused high bit so the edit affects only the requested color.
    auto value=unsigned(rgb[0])|(unsigned(rgb[1])<<5)|(unsigned(rgb[2])<<10)|(unsigned(image_[p+1]&128)<<8);
    std::array<uint8_t,2> bytes{uint8_t(value),uint8_t(value>>8)};
    return edit(p,bytes);
}
} // namespace retro
