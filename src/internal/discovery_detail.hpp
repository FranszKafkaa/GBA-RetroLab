#pragma once
#include "retrolab/core.hpp"

namespace retro::discovery_detail {
inline bool is_work_ram_address(unsigned a, unsigned w) {
    if (w != 1 && w != 2 && w != 4)
        return false;
    return a % w == 0 && ((a >= ewram_base && a < ewram_base + 0x40000) ||
                          (a >= iwram_base && a < iwram_base + 0x8000));
}
} // namespace retro::discovery_detail
