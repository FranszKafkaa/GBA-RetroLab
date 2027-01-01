#include "retrolab/debug.hpp"
#include <iostream>
using namespace retro;
#define CHECK(x) do { if(!(x)) throw std::runtime_error(#x); } while(false)
void dma(Bus& bus,uint32_t source,uint32_t destination,unsigned count=1) {
    bus.write(io_base+0xd4,4,source,0,0);
    bus.write(io_base+0xd8,4,destination,0,0);
    bus.write(io_base+0xdc,4,0x84000000|count,0,0);
    bus.service_dma(rom_base,0);
}
int main() {
    std::vector<uint8_t> rom(128);
    rom[0]=0x11;rom[1]=0xdf;rom[2]=0x0b;rom[3]=0xdf;
    const uint8_t lz[]{0x10,8,0,0,0x20,'A','B',0x30,1};
    std::copy(std::begin(lz),std::end(lz),rom.begin()+16);
    rom[32]=0xa1;rom[33]=0xb2;
    Bus bus(rom);Coverage coverage(bus.rom_size());bus.set_trace(&coverage);
    dma(bus,rom_base+32,ewram_base+0x100);
    dma(bus,ewram_base+0x40100,vram_base+0x100);
    auto path=coverage.provenance().at(vram_base+0x101);
    CHECK(path.count==3 && path.addresses[0]==rom_base+33 && path.addresses[1]==ewram_base+0x101 && path.addresses[2]==vram_base+0x101);
    bus.write(ewram_base+0x101,1,0,0,0);
    CHECK(coverage.provenance().at(vram_base+0x101).addresses[0]==rom_base+33);
    dma(bus,ewram_base+0x100,vram_base+0x200);
    CHECK(coverage.provenance().at(vram_base+0x201).addresses[0]==ewram_base+0x101);
    bus.patch_video_halfword(vram_base+0x100,0x2222);
    CHECK(coverage.provenance().at(vram_base+0x101).count==0);
    Cpu cpu(bus);cpu.set_cpsr(0x3f);
    cpu.state.r[0]=rom_base+16;cpu.state.r[1]=ewram_base+0x300;cpu.step();
    cpu.state.r[0]=ewram_base+0x300;cpu.state.r[1]=vram_base+0x300;cpu.state.r[2]=4;cpu.step();
    path=coverage.provenance().at(vram_base+0x303);
    CHECK(path.count==3 && path.addresses[0]==rom_base+16 && path.addresses[1]==ewram_base+0x303);
    CHECK(path.kinds[0]==ResourceTransferKind::lz77 && path.kinds[1]==ResourceTransferKind::bios_copy);
    CHECK(bus.peek(vram_base+0x300,4)==0x42414241);
    // LDR r0,[r1] ; STR r0,[r2] ; MOV r0,r0 ; STR r0,[r3]
    Bus copies({0x00,0x00,0x91,0xe5,0x00,0x00,0x82,0xe5,
                0x00,0x00,0xa0,0xe1,0x00,0x00,0x83,0xe5});
    Coverage copycov(copies.rom_size());copies.set_trace(&copycov);
    Cpu copier(copies);
    copier.state.r[1]=rom_base;copier.state.r[2]=ewram_base;copier.state.r[3]=ewram_base+4;
    copier.step();copier.step();copier.step();copier.step();
    CHECK(copycov.provenance().at(ewram_base+1).addresses[0]==rom_base+1);
    CHECK(copycov.provenance().at(ewram_base+1).kinds[0]==ResourceTransferKind::cpu_copy);
    CHECK(copycov.provenance().at(ewram_base+4).count==0);
    coverage.pause();
    CHECK(coverage.provenance().at(vram_base+0x303).count==0);
    std::cout<<"provenance tests passed\n";
}
