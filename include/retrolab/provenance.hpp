#pragma once
#include "retrolab/core.hpp"

namespace retro {
// Current per-byte lineage. Each edge is a declared hardware/BIOS
// transfer, not a coincidental read/write value match.
uint32_t canonical_resource_address(uint32_t address);
struct ResourcePath {
    std::array<uint32_t,5> addresses{};
    std::array<ResourceTransferKind,4> kinds{};
    uint64_t cycle{};
    uint32_t pc{};
    uint8_t count{};
    bool truncated{};
};
class Provenance {
public:
    explicit Provenance(unsigned rom_size);
    ResourcePath at(uint32_t address) const;
    void invalidate(uint32_t address,unsigned width,uint64_t cycle);
    void transfer(const ResourceTransfer&);
    void cpu_memory(const CpuMemoryTransfer&);
    void clear();
private:
    unsigned rom_size_;
    std::vector<ResourcePath> paths_;
    CpuMemoryTransfer last_load_{};
    std::array<ResourcePath,4> load_paths_{};
    ResourcePath source_path(uint32_t address) const;
    void append(ResourcePath,uint32_t destination,ResourceTransferKind,uint64_t cycle,uint32_t pc);
};
} // namespace retro
