#include "retrolab/mod_resource.hpp"
#include <limits>
namespace retro {
std::optional<std::size_t> raw_rom_offset(const Bus& bus,const Provenance& provenance,
    std::span<const uint8_t> original,uint32_t address,std::size_t length,uint64_t before_cycle) {
    if(!length || length>original.size() || length-1>UINT32_MAX-address || !before_cycle)return {};
    std::optional<std::size_t> start;
    for(std::size_t i=0;i<length;++i) {
        const auto target=address+uint32_t(i);
        const auto path=provenance.at(target);
        if(path.count<2 || path.count>path.addresses.size() || path.truncated ||
           path.cycle>=before_cycle || path.addresses[path.count-1]!=canonical_resource_address(target))return {};
        const auto source=path.addresses[0];
        if(source<rom_base || source-rom_base>=original.size())return {};
        const auto off=std::size_t(source-rom_base);
        if(!start)start=off;
        if(off!=*start+i)return {};
        for(unsigned n=0;n+1<path.count;++n) {
            const auto kind=path.kinds[n];
            if(kind!=ResourceTransferKind::dma && kind!=ResourceTransferKind::bios_copy &&
               kind!=ResourceTransferKind::cpu_copy)return {};
        }
        try {
            if(bus.peek(source,1)!=original[off] || bus.peek(target,1)!=original[off])return {};
        } catch(const std::runtime_error&) {return {};}
    }
    return start;
}
}
