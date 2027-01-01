#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace retro {
inline constexpr std::size_t mod_rom_limit=32u*1024*1024;
inline constexpr std::size_t mod_patch_limit=128u*1024*1024;

enum class PatchFormat { ips, bps };
PatchFormat detect_patch(std::span<const uint8_t> patch);
// The first RetroMod milestone deliberately supports same-size cartridges.
// The source is never mutated. Invalid inputs throw before returning a result.
std::vector<uint8_t> create_patch(std::span<const uint8_t> source,
                                  std::span<const uint8_t> target,PatchFormat);
std::vector<uint8_t> apply_patch(std::span<const uint8_t> source,
                                 std::span<const uint8_t> patch);

// A detached, reversible edit session. The immutable original is used
// when exporting a patch; the working image can be loaded in a new Bus.
class ModSession {
public:
    explicit ModSession(std::vector<uint8_t> original,std::size_t history_limit=64);
    std::span<const uint8_t> original()const{return original_;}
    std::span<const uint8_t> image()const{return image_;}
    std::size_t changed_bytes()const;
    bool edit(std::size_t offset,std::span<const uint8_t> bytes);
    // Uncompressed, row-major GBA 8x8 graphics (low nibble first in 4bpp).
    std::array<uint8_t,64> tile(std::size_t offset,unsigned bpp)const;
    bool edit_tile(std::size_t offset,unsigned bpp,std::span<const uint8_t,64> pixels);
    // Native RGB555 channels, each 0..31, palette index 0..255.
    std::array<uint8_t,3> color(std::size_t offset,unsigned index)const;
    bool edit_color(std::size_t offset,unsigned index,std::array<uint8_t,3> rgb);
    bool import_patch(std::span<const uint8_t> patch);
    std::vector<uint8_t> export_patch(PatchFormat format)const;
    bool undo();
    bool redo();
    bool reset();
private:
    struct Change {
        std::size_t offset;
        std::vector<uint8_t> before,after;
        std::size_t size()const{return before.size()+after.size();}
    };
    std::vector<uint8_t> original_,image_;
    std::vector<Change> history_;
    std::size_t cursor_{},history_limit_;
    static constexpr std::size_t memory_limit=64u*1024*1024;
    bool replace(std::span<const uint8_t> target);
    bool commit(std::size_t offset,std::span<const uint8_t> bytes);
};
} // namespace retro
