#include "retrolab/core.hpp"
#include "internal/state_hash.hpp"
#include <string_view>
#include <algorithm>
#include <iomanip>
#include <sstream>
#include <utility>

namespace retro {
namespace {
void validate_access(uint32_t address, uint8_t width) {
    if ((width != 1 && width != 2 && width != 4) || address % width != 0)
        throw std::runtime_error("Unsupported access width or alignment: " + hex(address));
}
bool range_contains(uint32_t address, uint8_t width, uint32_t base, size_t size) {
    return address >= base && uint64_t(address - base) + width <= size;
}
bool save_bus_address(uint32_t address) {
    return address >= 0x0e000000 && address < 0x10000000;
}
bool unused_memory(uint32_t address) {
    return (address >= 0x4000 && address < ewram_base) || address >= 0x10000000;
}

} // namespace
std::string hex(uint32_t x) {
    std::ostringstream out;
    out << "0x" << std::hex << std::uppercase << std::setw(8) << std::setfill('0') << x;
    return out.str();
}
Bus::Bus(std::vector<uint8_t> rom, TraceSink* trace)
    : rom_(std::make_shared<const std::vector<uint8_t>>(std::move(rom))), ewram_(256 * 1024),
      iwram_(32 * 1024), trace_(trace) {
    rom_hash_=hash_bytes(*rom_);
    schedule_pwm();
    sound_regs_[(0x88 - 0x60) / 2] = 0x200; // SOUNDBIAS
    if (rom_->size() >= 0xb0)
        video_.advance2_ =
            std::string_view(reinterpret_cast<const char*>(rom_->data() + 0xac), 4) == "AA2E";
    auto has_marker = [&](std::string_view marker) {
        return std::search(rom_->begin(), rom_->end(), marker.begin(), marker.end()) != rom_->end();
    };
    if (has_marker("EEPROM_V"))
        eeprom_.data.resize(8192, 255);
    else if (has_marker("SRAM_V") || has_marker("SRAM_F_V"))
        sram_.resize(32 * 1024, 0xff);
    if (rom_->size() > 32u * 1024 * 1024)
        throw std::runtime_error("ROM exceeds 32 MiB");
}
std::span<const uint8_t> Bus::readable(uint32_t address, uint8_t width) const {
    validate_access(address, width);
    if (range_contains(address, width, 0, vectors_.size()))
        return std::span(vectors_).subspan(address, width);
    if (address >= rom_base && address < 0x0e000000 &&
        range_contains(address & 0x1ffffff, width, 0, rom_->size()))
        return std::span(*rom_).subspan(address & 0x1ffffff, width);
    if (address >= palette_base && address < rom_base)
        return video_.memory(address).first(width);
    if ((address & 0xff000000) == ewram_base)
        return std::span(ewram_).subspan(address & 0x3ffff, width);
    if ((address & 0xff000000) == iwram_base)
        return std::span(iwram_).subspan(address & 0x7fff, width);
    throw std::runtime_error("Unmapped read: " + hex(address));
}
std::span<uint8_t> Bus::writable(uint32_t address, uint8_t width) {
    validate_access(address, width);
    if (address >= palette_base && address < rom_base)
        return video_.memory(address).first(width);
    if ((address & 0xff000000) == ewram_base)
        return std::span(ewram_).subspan(address & 0x3ffff, width);
    if ((address & 0xff000000) == iwram_base)
        return std::span(iwram_).subspan(address & 0x7fff, width);
    throw std::runtime_error("Unmapped or read-only write: " + hex(address));
}
std::span<const uint8_t> Bus::text_region(uint32_t base) const {
    if(base==rom_base)return *rom_;
    if(base==ewram_base)return ewram_;
    if(base==iwram_base)return iwram_;
    return {};
}
bool Bus::patch_rom(uint32_t address,std::span<const uint8_t> bytes) {
    if(address<rom_base+0xc0 || uint64_t(address-rom_base)+bytes.size()>rom_->size() || bytes.empty())
        return false;
    auto updated=std::make_shared<std::vector<uint8_t>>(*rom_);
    std::copy(bytes.begin(),bytes.end(),updated->begin()+(address-rom_base));
    rom_=std::move(updated);
    rom_hash_=hash_bytes(*rom_);
    if(trace_) trace_->on_debug_patch(address,uint32_t(bytes.size()));
    return true;
}
void Bus::patch_ram(uint32_t address, uint8_t width, uint32_t value) {
    if ((address >> 24) != 2 && (address >> 24) != 3)
        throw std::runtime_error("Expected work RAM");
    auto bytes = writable(address, width);
    for (size_t i = 0; i < bytes.size(); ++i)
        bytes[i] = uint8_t(value >> (8 * i));
    if(trace_) trace_->on_debug_patch(address,width);
}
void Bus::patch_video_halfword(uint32_t address, uint16_t value) {
    if ((address & 1) || !((address >= vram_base && address < vram_base + 0x18000) ||
                            (address >= oam_base && address < oam_base + 1024)))
        throw std::runtime_error("Expected aligned physical VRAM/OAM address");
    auto bytes = writable(address, 2);
    bytes[0] = uint8_t(value);
    bytes[1] = uint8_t(value >> 8);
    if(trace_) trace_->on_debug_patch(address,2);
}
// Debugger and discovery reads do not advance clocks or consume EEPROM bits.
uint32_t Bus::peek(uint32_t address, uint8_t width) const {
    if (vectors_.empty() && address >= 24 && address < 48) {
        // ARM IRQ bridge: save volatile registers, call the cartridge handler
        // at [0x03fffffc], restore registers and return using SPSR.
        constexpr uint32_t bridge[]{0xe92d500f, 0xe3a00301, 0xe1a0e00f,
                                    0xe510f004, 0xe8bd500f, 0xe25ef004};
        validate_access(address, width);
        auto word = bridge[(address - 24) / 4] >> (8 * (address & 3));
        return width == 4 ? word : width == 2 ? word & 65535 : word & 255;
    }
    if (save_bus_address(address) && !sram_.empty()) {
        validate_access(address, width);
        // The cartridge save bus is eight bits wide. Wider reads repeat its byte.
        uint32_t byte = sram_[address & 0x7fff];
        return byte * (width == 4 ? 0x01010101u : width == 2 ? 0x0101u : 1u);
    }
    if (width == 2 && serial(address)) {
        validate_access(address, width);
        return eeprom_.peek();
    }
    if ((address >> 24) == 4) {
        validate_access(address, width);
        auto offset = (address - io_base) & ~1u;
        uint32_t value = read_io(offset);
        if (width == 4)
            value |= uint32_t(read_io(offset + 2)) << 16;
        return width == 1 ? (value >> (8 * (address & 1))) & 255 : value;
    }
    auto bytes = readable(address, width);
    uint32_t value = 0;
    for (size_t i = 0; i < bytes.size(); ++i)
        value |= uint32_t(bytes[i]) << (i * 8);
    return value;
}
// The GBA does not signal a bus fault for CPU data accesses to unused
// memory. The internal instruction prefetch (not Game Pak WAITCNT) supplies
// the undriven bus value. See GBATEK, "Reading from Unused Memory".
uint32_t Bus::open_bus_word(uint32_t pc) const {
    try {
        if (last_fetch_width_ == 4)
            return peek(pc + 8, 4);
        const uint32_t next = peek(pc + 4, 2);
        const unsigned region = pc >> 24;
        if (region == 0 || region == 7) {
            auto first = pc & 2 ? peek(pc + 2, 2) : next;
            auto second = pc & 2 ? next : peek(pc + 6, 2);
            return first | (second << 16);
        }
        if (region == 3) {
            // Common IWRAM pipeline case. A preceding data load or DMA
            // can replace the old halfword; exact latch behavior is future work.
            const auto old = peek(pc + 2, 2);
            return pc & 2 ? old | (next << 16) : next | (old << 16);
        }
        return next | (next << 16); // THUMB on a 16-bit memory region.
    } catch (const std::runtime_error&) {
        // If the approximate prefetch falls beyond mapped code, retain
        // the most recent successful fetch instead of failing the data access.
        return last_fetch_width_ == 2 ? last_fetch_value_ | (last_fetch_value_ << 16)
                                      : last_fetch_value_;
    }
}
uint32_t Bus::read(uint32_t address, uint8_t width, AccessKind kind, uint32_t pc,
                   uint64_t instruction) {
    validate_access(address, width);
    charge(address, width, kind == AccessKind::fetch);
    uint32_t value;
    if (address < 0x4000 && kind != AccessKind::fetch && (pc >= 0x4000 || active_ >= 0)) {
        // Outside the BIOS, only the last fetched vector word is visible.
        value = vector_latch_ >> (8 * (address & 3));
        if (width < 4)
            value &= width == 1 ? 0xff : 0xffff;
    } else if (kind == AccessKind::read && active_ < 0 && unused_memory(address)) {
        value = open_bus_word(pc) >> (8 * (address & 3));
        if (width < 4)
            value &= width == 1 ? 0xff : 0xffff;
    } else {
        value = peek(address, width);
        if (kind == AccessKind::fetch && address < 0x4000)
            vector_latch_ = vectors_.size() >= (address & ~3u) + 4 ? peek(address & ~3u, 4) : value;
    }
    if (kind == AccessKind::fetch) {
        last_fetch_width_ = width;
        last_fetch_value_ = value;
    }
    if (width == 2 && serial(address) && eeprom_.response)
        --eeprom_.response;
    if (trace_)
        trace_->on_access({instruction, pc, address, value, width, kind, cycles_, active_});
    return value;
}
void Bus::write(uint32_t address, uint8_t width, uint32_t value, uint32_t pc,
                uint64_t instruction) {
    validate_access(address, width);
    if (width == 1)
        value &= 0xff;
    else if (width == 2)
        value &= 0xffff;
    charge(address, width);
    if (save_bus_address(address) && !sram_.empty())
        sram_[address & 0x7fff] = uint8_t(value);
    else if (width == 2 && serial(address))
        eeprom_.send(value);
    else if ((address >> 24) == 4) {
        auto offset = (address - io_base) & ~1u;
        unsigned shift = 8 * (address & 1);
        write_io(offset, uint16_t(value << shift), width == 1 ? uint16_t(255 << shift) : 0xffff);
        if (width == 4)
            write_io(offset + 2, uint16_t(value >> 16), 0xffff);
    } else if (address >= 0x4000 && !unused_memory(address)) {
        // Writes to BIOS and unused memory are ignored but still traced.
        if (width == 1 && address >= palette_base && address < rom_base) {
            auto offset = address & 0x1ffff;
            if (offset >= 0x18000)
                offset -= 0x8000;
            const auto obj_start = (display_ & 7) < 3 ? 0x10000u : 0x14000u;
            if (address < oam_base && (address < vram_base || offset < obj_start)) {
                auto pair = writable(address & ~1u, 2);
                pair[0] = pair[1] = uint8_t(value);
            }
        } else {
            auto bytes = writable(address, width);
            for (size_t i = 0; i < bytes.size(); ++i)
                bytes[i] = uint8_t(value >> (i * 8));
        }
    }
    if (trace_)
        trace_->on_access(
            {instruction, pc, address, value, width, AccessKind::write, cycles_, active_});
}
bool Bus::serial(uint32_t address) const {
    return (address >> 24) == 13 && !eeprom_.data.empty() &&
           (rom_->size() <= 0x1000000 || address >= 0xdffff00);
}
void Bus::Eeprom::begin(unsigned length) {
    if (length == 9 || length == 73)
        bits = 6;
    else if (length == 17 || length == 81)
        bits = 14;
    else
        throw std::runtime_error("Unsupported EEPROM DMA length");
    position = address = command = response = 0;
}
void Bus::Eeprom::send(unsigned value) {
    if (!bits)
        return;
    unsigned bit = value & 1, bit_position = position++;
    if (bit_position < 2)
        command = 2 * command + bit;
    else if (bit_position < bits + 2)
        address = (2 * address + bit) & 1023;
    else if (command == 3) {
        response = 68;
        bits = 0;
    } else if (command == 2 && bit_position < bits + 66) {
        unsigned bit_offset = bit_position - bits - 2;
        auto& byte = data[address * 8 + bit_offset / 8];
        byte = uint8_t(2 * byte + bit);
    } else
        bits = 0;
}
unsigned Bus::Eeprom::peek() const {
    if (!response)
        return 1;
    if (response > 64)
        return 0;
    unsigned bit_offset = 64 - response;
    return (data[address * 8 + bit_offset / 8] >> (7 - bit_offset % 8)) & 1;
}
std::vector<uint8_t> demo_rom() {
    std::vector<uint8_t> rom(0x34);
    constexpr uint32_t words[] = {0xe3a00302, 0xe3a01402, 0xe5902030, 0xe5812000, 0xe3a0300a,
                                  0xe2933014, 0xe353001e, 0x03a04001, 0x13a04002};
    auto write_word = [&](size_t offset, uint32_t word) {
        for (unsigned i = 0; i < 4; ++i)
            rom[offset + i] = uint8_t(word >> (8 * i));
    };
    for (size_t i = 0; i < std::size(words); ++i)
        write_word(i * 4, words[i]);
    write_word(0x30, 0x12345678);
    return rom;
}
RomHeader inspect_header(std::span<const uint8_t> b) {
    if (b.size() < 0xc0)
        throw std::runtime_error("GBA header requires at least 192 bytes");
    auto read_text = [&](size_t start, size_t length) {
        std::string s;
        for (size_t i = start; i < start + length && b[i]; ++i)
            s += b[i] >= 32 && b[i] <= 126 ? char(b[i]) : '?';
        return s;
    };
    uint8_t checksum = 0;
    for (size_t i = 0xa0; i <= 0xbc; ++i)
        checksum = uint8_t(checksum - b[i]);
    checksum = uint8_t(checksum - 0x19);
    return {read_text(0xa0, 12),
            read_text(0xac, 4),
            read_text(0xb0, 2),
            b[0xbc],
            b[0xbd],
            checksum,
            b[0xb2]};
}
} // namespace retro
