#pragma once
#include "retrolab/provenance.hpp"
#include <optional>

namespace retro {
// Every byte must have an observed, untruncated, literal-copy lineage
// from consecutive ROM bytes, written before the selected scanline.
// Never infer a ROM offset merely from matching pixel values.
std::optional<std::size_t> raw_rom_offset(const Bus&,const Provenance&,
    std::span<const uint8_t> original,uint32_t address,std::size_t length,uint64_t before_cycle);
}
