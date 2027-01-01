#include "retrolab/provenance.hpp"
#include <algorithm>
#include <optional>

namespace retro {
uint32_t canonical_resource_address(uint32_t address) {
    switch(address>>24) {
        case 2:return ewram_base+(address&0x3ffff);
        case 3:return iwram_base+(address&0x7fff);
        case 5:return palette_base+(address&1023);
        case 6:return vram_base+((address&0x1ffff)>=0x18000?(address&0x1ffff)-0x8000:(address&0x1ffff));
        case 7:return oam_base+(address&1023);
        default:return address>=rom_base&&address<0x0e000000?rom_base+(address&0x1ffffff):address;
    }
}
namespace {
constexpr unsigned memory_size=0x40000+0x8000+0x18000+2048;
std::optional<unsigned> index(uint32_t address) {
    auto a=canonical_resource_address(address);
    switch(a>>24) {
        case 2:return a-ewram_base;
        case 3:return 0x40000+a-iwram_base;
        case 6:return 0x48000+a-vram_base;
        case 5:return 0x60000+a-palette_base;
        case 7:return 0x60400+a-oam_base;
        default:return {};
    }
}
}
Provenance::Provenance(unsigned size):rom_size_(size),paths_(memory_size) {}
ResourcePath Provenance::at(uint32_t address) const {
    auto i=index(address);
    return i?paths_[*i]:ResourcePath{};
}
void Provenance::clear() {std::fill(paths_.begin(),paths_.end(),ResourcePath{});last_load_={};}
void Provenance::invalidate(uint32_t address,unsigned width,uint64_t cycle) {
    for(unsigned i=0;i<width;++i) if(auto n=index(address+i)) {
        paths_[*n].count=0;
        paths_[*n].cycle=cycle;
    }
}
ResourcePath Provenance::source_path(uint32_t address) const {
    address=canonical_resource_address(address);
    if(address>=rom_base && address<0x0e000000 && address-rom_base>=rom_size_) return {};
    auto path=at(address);
    if(!path.count) {path={};path.count=1;path.addresses[0]=address;}
    return path;
}
void Provenance::append(ResourcePath path,uint32_t destination,ResourceTransferKind kind,uint64_t cycle,uint32_t pc) {
    auto dest=index(destination);
    if(!dest || !path.count) return;
    if(path.count==path.addresses.size()) {
        std::move(path.addresses.begin()+1,path.addresses.end(),path.addresses.begin());
        std::move(path.kinds.begin()+1,path.kinds.end(),path.kinds.begin());
        --path.count;path.truncated=true;
    }
    path.kinds[path.count-1]=kind;
    path.addresses[path.count++]=canonical_resource_address(destination);
    path.cycle=cycle;path.pc=pc;
    paths_[*dest]=path;
}
void Provenance::transfer(const ResourceTransfer& e) {
    if((e.width!=1&&e.width!=2&&e.width!=4)||!index(e.destination) ||
       (e.width==1 && e.destination>=palette_base && e.destination<rom_base)) return;
    std::array<ResourcePath,4> previous{};
    for(unsigned i=0;i<e.width;++i) {
        auto src=canonical_resource_address(e.source+(e.kind==ResourceTransferKind::lz77?0:i));
        if(e.kind==ResourceTransferKind::lz77) {
            if(src>=rom_base && src<0x0e000000 && src-rom_base>=rom_size_) continue;
            previous[i].count=1;previous[i].addresses[0]=src;
        } else previous[i]=source_path(src);
    }
    for(unsigned i=0;i<e.width;++i)
        append(previous[i],e.destination+i,e.kind,e.cycle,e.pc);
}
void Provenance::cpu_memory(const CpuMemoryTransfer& e) {
    if(e.width!=1&&e.width!=2&&e.width!=4) return;
    if(e.load) {
        last_load_=e;
        for(unsigned i=0;i<e.width;++i) load_paths_[i]=source_path(e.address+i);
        return;
    }
    if(e.width==1 && e.address>=palette_base && e.address<rom_base) {last_load_={};return;}
    const auto& l=last_load_;
    // Only adjacent, actually executed aligned LDR/STR on the same
    // architectural register and bank. No inference from equal values alone.
    if(l.width>=e.width && l.reg==e.reg && l.instruction+1==e.instruction &&
       l.pc+((l.cpsr&32)?2:4)==e.pc && (l.cpsr&63)==(e.cpsr&63)) {
        auto mask=e.width==4?UINT32_MAX:(1u<<(8*e.width))-1;
        if((l.value&mask)==(e.value&mask))
            for(unsigned i=0;i<e.width;++i)
                append(load_paths_[i],e.address+i,ResourceTransferKind::cpu_copy,e.cycle,e.pc);
    }
    last_load_={};
}
} // namespace retro
