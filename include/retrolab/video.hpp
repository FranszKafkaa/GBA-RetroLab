#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace retro {
inline constexpr uint32_t palette_base = 0x05000000, vram_base = 0x06000000, oam_base = 0x07000000;
class Video {
  public:
    static constexpr int width = 240, height = 160;
    enum class Aspect { original, wide10, wide9 };
    static constexpr int columns(Aspect aspect) {
        return aspect == Aspect::wide9 ? 284 : aspect == Aspect::wide10 ? 256 : width;
    }
    static constexpr int margin = 22, full = width + 2 * margin;
    using Frame = std::array<uint16_t, width * height>;
    const Frame& frame() const {
        return front_;
    }
    // Copy a centered row from one completed frame, even when paused.
    void copy_row(int y, Aspect aspect, std::span<uint16_t> out) const;
    struct Sprite {
        int id, w, h, attr, position, style;
        unsigned tile;
    };
    std::vector<Sprite> sprites() const;
    int sprite_color(const Sprite&, int x, int y) const;
    uint64_t frames() const {
        return frames_;
    }

  private:
    friend class Bus;
    Frame front_{}, back_{};
    using Wings = std::array<uint16_t, 2 * margin * height>;
    Wings sides_{}, next_sides_{};
    bool advance2_{};
    uint64_t frames_{};
    std::array<uint8_t, 1024> palette_{}, oam_{};
    std::vector<uint8_t> vram_ = std::vector<uint8_t>(0x18000);
    std::array<uint16_t, 44> regs_{};
    std::array<int32_t, 4> origin_{};
    uint16_t reg(unsigned off) const {
        return regs_[off / 2];
    }
    void set_reg(unsigned offset, uint16_t value);
    std::span<uint8_t> memory(uint32_t address);
    std::span<const uint8_t> memory(uint32_t address) const;
    void draw(int y, uint16_t display);
    int background(int bg, int x, int y, int mode) const;
    struct Pixel {
        int color = -1, layer = 5, priority = 4;
        bool semi = false;
    };
    int object_index(int display, int style, bool wide, int w, int u, int v) const;
    void objects(int y, uint16_t display, std::array<Pixel, full>& row,
                 std::array<bool, full>& window) const;
    int effect(Pixel top, Pixel below) const;
};
std::vector<uint8_t> video_demo();
uint32_t rgb888(uint16_t color);
} // namespace retro
