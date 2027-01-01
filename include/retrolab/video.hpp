#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <memory>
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
    enum class PixelKind : uint8_t { none, background, affine, object, bitmap };
    struct PixelSource {
        uint32_t reference{}, graphic{}, pixel{};
        uint16_t entry{}, palette{};
        int16_t screen_x{}, screen_y{};
        PixelKind kind{};
        uint8_t layer{}, bpp{}, u{}, v{}, flags{};
        bool valid() const { return kind != PixelKind::none; }
        bool rectifiable() const { return flags & 4; }
        bool operator==(const PixelSource&) const = default;
    };
    PixelSource source_at(int x, int y) const;
    bool has_source_frame() const { return bool(source_front_); }
    PixelSource candidate_at(const PixelSource& anchor, int x, int y) const;
    Frame preview_frame() const; // isolated render of current registers/VRAM
    // Copy a centered row from one completed frame, even when paused.
    void copy_row(int y, Aspect aspect, std::span<uint16_t> out) const;
    struct Sprite {
        int id, w, h, attr, position, style;
        unsigned tile;
    };
    std::vector<Sprite> sprites() const;
    int sprite_color(const Sprite&, int x, int y) const;
    uint64_t state_hash() const;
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
    using SourceFrame = std::array<PixelSource, width * height>;
    std::shared_ptr<SourceFrame> source_front_, source_back_;
    bool capture_sources_{};
    void set_pixel_capture(bool enabled);
    void finish_source_frame();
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
    int background(int bg, int x, int y, int mode, PixelSource* source = nullptr) const;
    struct Pixel {
        int color = -1, layer = 5, priority = 4;
        bool semi = false;
        PixelSource source{};
    };
    PixelSource object_candidate(unsigned id, int x, int y) const;
    int object_index(int display, int style, bool wide, int w, int u, int v, PixelSource* source = nullptr) const;
    void objects(int y, uint16_t display, std::array<Pixel, full>& row,
                 std::array<bool, full>& window) const;
    int effect(Pixel top, Pixel below) const;
};
std::vector<uint8_t> video_demo();
uint32_t rgb888(uint16_t color);
} // namespace retro
