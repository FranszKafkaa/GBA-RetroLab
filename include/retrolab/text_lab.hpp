#pragma once
#include "retrolab/debug.hpp"
#include <string_view>
#include <optional>

namespace retro {
struct TextBounds {
    int left{}, top{}, right{}, bottom{}; // half-open screen pixels
    bool contains(int x,int y) const { return x>=left && x<right && y>=top && y<bottom; }
    bool valid() const { return left>=0 && top>=0 && right<=Video::width && bottom<=Video::height && left<right && top<bottom; }
};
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
    std::optional<TextBounds> word_bounds;
    bool select(const Bus&, int x, int y);
    bool select_word(const Bus&, TextBounds, int x, int y);
    bool select_recognized_word(const Bus&, TextBounds, int click_x, int click_y);
    bool prepare_word(const Bus&, std::string_view);
    bool resize(const Bus&, unsigned count);
    bool prepare_text(const Bus&, std::string_view);
    bool prepare_isolated_text(const Bus&, std::string_view);
    bool prepare_value(const Bus&, unsigned value);
    bool apply(Bus&);
    bool revert(Bus&);
    void cancel() { pending.clear(); status = "Edit cancelled"; }
};
} // namespace retro
