#include "retrolab/mod_resource.hpp"
#include "retrolab/debug.hpp"
#include <iostream>
using namespace retro;
#define CHECK(x) do { if(!(x)) throw std::runtime_error(#x); } while(false)
void dma(Bus& bus,uint32_t source,uint32_t dest,unsigned words) {
    bus.write(io_base+0xd4,4,source,0,0);
    bus.write(io_base+0xd8,4,dest,0,0);
    bus.write(io_base+0xdc,4,0x84000000|words,0,0);
    bus.service_dma(rom_base,0);
}
int main() {
    std::vector<uint8_t> rom(256);for(unsigned n=0;n<rom.size();++n)rom[n]=uint8_t(n);
    Bus bus(rom);Coverage cov(bus.rom_size());bus.set_trace(&cov);
    dma(bus,rom_base+32,ewram_base+0x100,16);
    dma(bus,ewram_base+0x100,vram_base+0x100,16);
    auto cutoff=bus.cycles()+1;
    CHECK(raw_rom_offset(bus,cov.provenance(),rom,vram_base+0x100,32,cutoff)==32);
    CHECK(raw_rom_offset(bus,cov.provenance(),rom,vram_base+0x100,64,cutoff)==32);
    CHECK(!raw_rom_offset(bus,cov.provenance(),rom,vram_base+0x100,64,0));
    CHECK(!raw_rom_offset(bus,cov.provenance(),rom,vram_base+0x100,65,cutoff));
    CHECK(!raw_rom_offset(bus,cov.provenance(),rom,vram_base+0x100,0,cutoff));
    auto wrong=rom;wrong[34]^=1;
    CHECK(!raw_rom_offset(bus,cov.provenance(),wrong,vram_base+0x100,32,cutoff));
    CHECK(!raw_rom_offset(bus,cov.provenance(),rom,0xffffffff,64,cutoff));
    bus.patch_video_halfword(vram_base+0x102,0xbeef);
    CHECK(!raw_rom_offset(bus,cov.provenance(),rom,vram_base+0x100,32,bus.cycles()+1));
    dma(bus,rom_base+32,vram_base+0x200,4);
    dma(bus,rom_base+96,vram_base+0x210,4);
    CHECK(!raw_rom_offset(bus,cov.provenance(),rom,vram_base+0x200,32,bus.cycles()+1));
    Provenance fake(bus.rom_size());
    for(unsigned i=0;i<32;i+=4)fake.transfer({rom_base+32+i,vram_base+0x200+i,0,0,4,ResourceTransferKind::lz77});
    CHECK(!raw_rom_offset(bus,fake,rom,vram_base+0x200,32,bus.cycles()+1));
    dma(bus,rom_base+160,palette_base+0x200,1);
    CHECK(raw_rom_offset(bus,cov.provenance(),rom,palette_base+0x202,2,bus.cycles()+1)==162);
    std::cout<<"mod resource tests passed\n";
}
