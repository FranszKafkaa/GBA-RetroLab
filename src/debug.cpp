#include "retrolab/debug.hpp"
#include <algorithm>

namespace retro {
namespace {
constexpr unsigned no_video = 0xffffffffu;
unsigned video_halfword(uint32_t address) {
    switch (address >> 24) {
    case 5: return 0xc200 + ((address & 1023) >> 1);
    case 6: {
        auto offset = address & 0x1ffff;
        return (offset >= 0x18000 ? offset - 0x8000 : offset) >> 1;
    }
    case 7: return 0xc000 + ((address & 1023) >> 1);
    default: return no_video;
    }
}
}

Coverage::Coverage(unsigned size)
    : bytes_(size), provenance_(size), stride_(std::max(1u, (size + cells - 1) / cells)), video_writes_(0xc400) {}
void Coverage::pause() {
    pending_ = {};
    last_dma_read_ = {};
    provenance_.clear();
    cursor_ = limit;
    std::fill(video_writes_.begin(), video_writes_.end(), WriteEvidence{});
}
Coverage::WriteEvidence Coverage::video_write(uint32_t address) const {
    auto i = video_halfword(address);
    return i == no_video ? WriteEvidence{} : video_writes_[i];
}
void Coverage::on_decompression(const DecompressionEvent& event) {
    if(event.source<rom_base||event.source>=0x0e000000||!event.length)return;
    auto existing=std::find_if(decompressions_.begin(),decompressions_.end(),[&](const auto& e){
        return e.source==event.source&&e.destination==event.destination;
    });
    if(existing!=decompressions_.end())decompressions_.erase(existing);
    if(decompressions_.size()>=128)decompressions_.erase(decompressions_.begin());
    decompressions_.push_back(event);
}
void Coverage::on_debug_patch(uint32_t address,uint32_t width) {
    if(address>=rom_base && address<0x0e000000) provenance_.clear();
    else provenance_.invalidate(address,width,UINT64_MAX);
    if(address>=palette_base&&address<rom_base) {
        for(unsigned i=0;i<width;i+=2) {
            auto n=video_halfword(address+i);
            if(n!=no_video) video_writes_[n]={};
        }
    }
}
void Coverage::on_access(const AccessEvent& event) {
    if(event.kind==AccessKind::write) {
        // Byte writes to video can replicate or be ignored. In either case
        // invalidating both bytes is conservative, never false attribution.
        const bool video_byte=event.width==1 && event.address>=palette_base && event.address<rom_base;
        provenance_.invalidate(video_byte?event.address&~1u:event.address,video_byte?2:event.width,event.cycle);
    }
    const auto dma = last_dma_read_;
    last_dma_read_ = {};
    if (event.kind == AccessKind::read && event.dma_channel >= 0)
        last_dma_read_ = event;
    if (event.kind == AccessKind::write && video_halfword(event.address) != no_video) {
        bool pair = dma.width && dma.dma_channel == event.dma_channel &&
                    dma.instruction == event.instruction && dma.width == event.width &&
                    dma.value == event.value;
        for (unsigned i = 0; i < event.width; i += 2) {
            auto n = video_halfword(event.address + i);
            if (n == no_video)
                continue;
            video_writes_[n] = event.width == 1 ? WriteEvidence{} : WriteEvidence{
                event.pc, pair ? dma.address + i : 0, event.cycle,
                uint16_t(event.value >> (8 * i)), event.dma_channel, true};
        }
    }
    // Pair only the two halves of one bus transfer, never arbitrary CPU reads/writes.
    if (pending_.width) {
        auto read = pending_;
        pending_.width = 0;
        bool pair = event.kind == AccessKind::write && event.instruction == read.instruction &&
                    event.dma_channel == read.dma_channel && event.width == read.width &&
                    event.value == read.value;
        record(read, pair ? event.address : 0);
    }
    if (event.kind == AccessKind::write || event.address < rom_base || event.address >= 0x0e000000)
        return;
    unsigned offset = event.address & 0x1ffffff;
    if (!event.width || offset + event.width > size())
        return;
    unsigned kind = event.kind == AccessKind::fetch ? code
                    : event.dma_channel >= 0        ? transfer
                                                    : data;
    for (unsigned i = offset; i < offset + event.width; ++i) {
        auto& block = blocks_[i / stride_];
        if (!bytes_[i]) {
            ++block.seen;
            ++seen_;
        }
        bytes_[i] |= kind;
        block.bits |= kind;
    }
    if (kind == transfer)
        pending_ = event;
    else
        record(event, 0);
}
void Coverage::record(const AccessEvent& event, uint32_t destination) {
    unsigned start = event.address & 0x1ffffff;
    unsigned kind = event.kind == AccessKind::fetch ? code
                    : event.dma_channel >= 0        ? transfer
                                                    : data;
    if (cursor_ < rows_.size()) {
        auto& last = rows_[cursor_];
        bool adjacent =
            next_ == start && last.kind == kind && last.width == event.width &&
            last.channel == event.dma_channel && (kind == code || last.pc == event.pc) &&
            (destination
                 ? last.destination && last.destination + (start - last.start) == destination
                 : !last.destination);
        if (adjacent) {
            next_ = start + event.width;
            last.end = std::max(last.end, next_);
            last.last = event.cycle;
            ++last.hits;
            return;
        }
    }
    next_ = start + event.width;
    Key key{start, event.pc, destination, kind, event.dma_channel, event.width};
    auto found = index_.find(key);
    if (found != index_.end()) {
        cursor_ = found->second;
        auto& existing = rows_[cursor_];
        existing.last = event.cycle;
        ++existing.hits;
        return;
    }
    cursor_ = rows_.size();
    if (rows_.size() == limit) {
        truncated_ = true;
        return;
    }
    index_[key] = rows_.size();
    rows_.push_back({start, start + event.width, event.pc, destination, event.cycle, event.cycle, 1,
                     event.dma_channel, kind, event.width});
}
std::vector<unsigned> Coverage::matches(unsigned cell) const {
    std::vector<unsigned> result;
    if (cell >= cells)
        return result;
    auto start = cell * stride_;
    for (unsigned i = 0; i < rows_.size(); ++i)
        if (rows_[i].start < start + stride_ && rows_[i].end > start)
            result.push_back(i);
    return result;
}
int Preview::pixel(const Bus& bus, unsigned start, unsigned end, unsigned x, unsigned y) const {
    if (x >= width() || y >= height() || start >= end)
        return -1;
    unsigned pos = y * width() + x;
    if (format == Format::rgb) {
        if (pos * 2 + 2 > end - start)
            return -1;
        unsigned a = rom_base + start + pos * 2;
        return (bus.peek(a, 1) | (bus.peek(a + 1, 1) << 8)) & 32767;
    }
    if (format != Format::indexed)
        pos = ((y / 8) * 16 + x / 8) * 64 + (y % 8) * 8 + x % 8;
    bool packed = format == Format::tile4;
    unsigned offset = packed ? pos / 2 : pos;
    if (offset >= end - start)
        return -1;
    unsigned index = bus.peek(rom_base + start + offset, 1);
    if (packed)
        index = ((index >> (4 * (pos % 2))) & 15) + 16 * (bank & 15);
    return bus.peek(palette_base + (object ? 512 : 0) + index * 2, 2) & 32767;
}

namespace {
PlayerTarget bounds(const Video::Sprite& sprite) {
    int scale = (sprite.attr & 0x300) == 0x300 ? 2 : 1;
    int x = sprite.position & 511, y = sprite.attr & 255;
    return {x >= 240 ? x - 512 : x, y >= 160 ? y - 256 : y, sprite.w * scale, sprite.h * scale,
            sprite.id};
}
} // namespace
int pick_sprite(const Video& video, std::span<const Video::Sprite> sprites, int x, int y) {
    int best = -1, priority = 4;
    for (const auto& sprite : sprites) {
        auto rect = bounds(sprite);
        int u = x - rect.x, v = y - rect.y;
        if (u < 0 || v < 0 || u >= rect.w || v >= rect.h)
            continue;
        int layer = (sprite.style >> 10) & 3;
        if (layer >= priority)
            continue;
        if (!(sprite.attr & 256) && video.sprite_color(sprite, u, v) < 0)
            continue;
        best = sprite.id;
        priority = layer;
    }
    return best;
}
PlayerTarget locate_player(const Bus&, std::span<const Video::Sprite> sprites, int pinned) {
    for (auto& sprite : sprites)
        if (sprite.id == pinned)
            return bounds(sprite);
    return {};
}
} // namespace retro
