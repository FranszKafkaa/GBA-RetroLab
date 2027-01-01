#pragma once
#include "retrolab/debug.hpp"
#include <string_view>

namespace retro {
// A frame-bound inspection and transactional edit of rendered graphics.
class TextLab {
  public:
    struct Patch { uint32_t address; uint16_t before, after; };
    Video::PixelSource focus{};
    int x{}, y{};
    unsigned length{1};
    uint64_t selected_frame{};
    std::vector<Video::PixelSource> cells;
    std::vector<Patch> pending, undo;
    std::string status;
    unsigned shared_uses{};
    bool select(const Bus&, int x, int y);
    bool resize(const Bus&, unsigned count);
    bool prepare_text(const Bus&, std::string_view);
    bool prepare_isolated_text(const Bus&, std::string_view);
    bool prepare_value(const Bus&, unsigned value);
    bool apply(Bus&);
    bool revert(Bus&);
    void cancel() { pending.clear(); status = "Edit cancelled"; }
};
} // namespace retro
