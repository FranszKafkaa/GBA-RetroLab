#pragma once
#include <cstdint>

namespace retro::video_detail {
inline int read_halfword(const auto& data, int offset) {
    return data[offset] | (data[offset + 1] << 8);
}
inline int snap_to_mosaic(int n, int size) {
    return n - ((n % (size + 1) + size + 1) % (size + 1));
}
inline int palette_index(uint8_t byte, int x, bool wide, int bank) {
    int index = wide ? byte : ((byte >> (4 * (x & 1))) & 15);
    return index && !wide ? bank * 16 + index : index;
}
} // namespace retro::video_detail
