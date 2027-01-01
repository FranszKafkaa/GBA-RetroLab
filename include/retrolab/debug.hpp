#pragma once
#include "retrolab/core.hpp"
#include "retrolab/provenance.hpp"
#include <map>
#include <tuple>

namespace retro {
struct Association {
    uint32_t start, end, pc, destination;
    uint64_t first, last, hits;
    int channel;
    unsigned kind, width;
};
class Coverage final : public TraceSink {
  public:
    enum Kind : unsigned { code = 1, data = 2, transfer = 4 };
    static constexpr unsigned cells = 512, limit = 4096;
    struct Block {
        unsigned seen{}, bits{};
    };
    explicit Coverage(unsigned size);
    void on_access(const AccessEvent&) override;
    void on_decompression(const DecompressionEvent&) override;
    void on_resource_transfer(const ResourceTransfer& event) override { provenance_.transfer(event); }
    void on_cpu_memory(const CpuMemoryTransfer& event) override { provenance_.cpu_memory(event); }
    void on_debug_patch(uint32_t address,uint32_t width) override;
    const Provenance& provenance() const { return provenance_; }
    std::span<const DecompressionEvent> decompressions() const {return decompressions_;}
    struct WriteEvidence {
        uint32_t pc{}, source{};
        uint64_t cycle{};
        uint16_t value{};
        int channel{-1};
        bool valid{};
    };
    WriteEvidence video_write(uint32_t address) const;
    unsigned size() const {
        return bytes_.size();
    }
    unsigned stride() const {
        return stride_;
    }
    unsigned observed() const {
        return seen_;
    }
    unsigned flags(unsigned offset) const {
        return bytes_.at(offset);
    }
    Block block(unsigned cell) const {
        return blocks_.at(cell);
    }
    std::vector<unsigned> matches(unsigned cell) const;
    const Association& row(unsigned i) const {
        return rows_.at(i);
    }
    bool truncated() const {
        return truncated_;
    }

  private:
    std::vector<uint8_t> bytes_;
    Provenance provenance_;
    std::array<Block, cells> blocks_{};
    unsigned stride_, seen_{};
    bool truncated_{};
    AccessEvent pending_{}, last_dma_read_{};
    std::vector<WriteEvidence> video_writes_;
    std::vector<DecompressionEvent> decompressions_;
    std::vector<Association> rows_;
    using Key = std::tuple<unsigned, unsigned, unsigned, unsigned, int, unsigned>;
    std::map<Key, unsigned> index_;
    unsigned cursor_ = limit, next_{};

  public:
    void pause();
    void record(const AccessEvent&, uint32_t destination);
};
struct PlayerTarget {
    int x{}, y{}, w{}, h{}, slot{-1}, second{-1};
    bool valid() const {
        return slot >= 0;
    }
};
// Coordinates use the original 240x160 viewport, including wrapped OBJ positions.
PlayerTarget locate_player(const Bus&, std::span<const Video::Sprite>, int pinned = -1);
int pick_sprite(const Video&, std::span<const Video::Sprite>, int x, int y);
class RamSearch {
  public:
    enum class Filter { changed, same, up, down, followX, followY };
    struct Entry {
        uint32_t address, previous, sample;
    };
    unsigned width = 2;
    bool signedValues = false;
    std::vector<Entry> rows;
    bool started() const {
        return started_;
    }
    void begin(const Bus&, PlayerTarget);
    bool narrow(const Bus&, PlayerTarget, Filter);
    int64_t number(uint32_t value) const;

  private:
    bool started_{};
    PlayerTarget target_;
    std::array<unsigned, 8> scroll_{};
    void snapshot(const Bus&, PlayerTarget);
};
enum class Format { rgb, indexed, tile4, tile8 };
struct Preview {
    Format format{};
    unsigned bank{};
    bool object{};
    unsigned width() const {
        return format == Format::tile4 || format == Format::tile8 ? 128 : 240;
    }
    unsigned height() const {
        return width() == 128 ? 128 : 160;
    }
    int pixel(const Bus&, unsigned start, unsigned end, unsigned x, unsigned y) const;
};
} // namespace retro
