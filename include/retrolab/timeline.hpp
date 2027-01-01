#pragma once
#include "retrolab/core.hpp"
#include <deque>
#include <optional>

namespace retro {
uint64_t machine_hash(const Bus&,const CpuState&);
struct MemoryChange {
    uint64_t frame{},cycle{};
    uint32_t address{},before{},after{},writer_pc{};
    unsigned writes{},changes{};
    int dma_channel{-1};
};
struct RestoredState {
    std::unique_ptr<Bus> bus;
    CpuState cpu;
    uint64_t hash{};
};
// Bounded frame history; retain checkpoints + input transitions.
class Timeline {
public:
    struct FrameInfo {uint64_t frame{},hash{};uint16_t keys{};bool checkpoint{};};
    explicit Timeline(unsigned capacity=601,unsigned interval=15);
    void clear(){records_.clear();cursor_=0;status_.clear();}
    void sync(const Bus&,const CpuState&);
    void record(const Bus&,const CpuState&,uint16_t keys);
    std::optional<RestoredState> seek(uint64_t frame);
    std::optional<MemoryChange> inspect(uint32_t address,uint8_t width,uint64_t frame);
    bool empty()const{return records_.empty();}
    size_t size()const{return records_.size();}
    uint64_t first()const{return empty()?0:records_.front().info.frame;}
    uint64_t last()const{return empty()?0:records_.back().info.frame;}
    uint64_t current()const{return empty()?0:records_[cursor_].info.frame;}
    uint64_t current_hash()const{return empty()?0:records_[cursor_].info.hash;}
    std::vector<FrameInfo> frames()const;
    const std::string& status()const{return status_;}
private:
    struct Record {FrameInfo info;std::unique_ptr<Bus> bus;CpuState cpu;};
    unsigned capacity_,interval_;
    std::deque<Record> records_;
    size_t cursor_{};
    std::string status_;
    RestoredState reconstruct(size_t index)const;
    Record checkpoint(const Bus&,const CpuState&,uint16_t,uint64_t hash)const;
};
} // namespace retro
