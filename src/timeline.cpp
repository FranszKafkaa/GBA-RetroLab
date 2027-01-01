#include "retrolab/timeline.hpp"
#include "retrolab/provenance.hpp"
#include "internal/state_hash.hpp"
#include <algorithm>

namespace retro {
namespace {
std::unique_ptr<Bus> detached(const Bus& bus) {
    auto copy=std::make_unique<Bus>(bus);
    copy->set_trace(nullptr);
    copy->set_pixel_capture(false);
    copy->set_direct_sound_capture(false);
    copy->set_pcm_capture(false);
    return copy;
}
}
uint64_t machine_hash(const Bus& bus,const CpuState& cpu) {
    StateHasher h;h.fields(bus.state_hash(),cpu.state_hash());return h.finish();
}
Timeline::Timeline(unsigned capacity,unsigned interval):
    capacity_(std::max(2u,capacity)),interval_(std::clamp(interval,1u,capacity_-1)) {}
Timeline::Record Timeline::checkpoint(const Bus& bus,const CpuState& cpu,uint16_t keys,uint64_t hash)const {
    return {{bus.video().frames(),hash,keys,true},detached(bus),cpu};
}
void Timeline::sync(const Bus& bus,const CpuState& cpu) {
    auto hash=machine_hash(bus,cpu);
    if(!empty() && current()==bus.video().frames() && hash==current_hash())return;
    clear();
    records_.push_back(checkpoint(bus,cpu,0,hash));
    status_="New history from current state.";
}
void Timeline::record(const Bus& bus,const CpuState& cpu,uint16_t keys) {
    auto frame=bus.video().frames(),hash=machine_hash(bus,cpu);
    if(empty()||frame!=current()+1) {
        clear();records_.push_back(checkpoint(bus,cpu,keys,hash));
        status_="History restarted after nonconsecutive frame.";
        return;
    }
    bool branched=cursor_+1<records_.size();
    while(cursor_+1<records_.size())records_.pop_back();
    bool save=(frame-first())%interval_==0;
    if(save)records_.push_back(checkpoint(bus,cpu,keys,hash));
    else records_.push_back({{frame,hash,keys,false},{},{}});
    while(records_.size()>capacity_) {
        records_.pop_front();
        while(!records_.front().info.checkpoint)records_.pop_front();
    }
    cursor_=records_.size()-1;
    status_=branched?"New branch; discarded future frames.":"Recording frames.";
}
RestoredState Timeline::reconstruct(size_t index)const {
    auto start=index;
    while(!records_[start].info.checkpoint)--start;
    auto bus=detached(*records_[start].bus);
    Cpu cpu(*bus);cpu.state=records_[start].cpu;
    auto hash=machine_hash(*bus,cpu.state);
    if(hash!=records_[start].info.hash)throw std::runtime_error("Checkpoint hash mismatch");
    for(size_t i=start+1;i<=index;++i) {
        bus->set_keys(records_[i].info.keys);
        unsigned steps=0;
        while(bus->video().frames()<records_[i].info.frame) {
            if(++steps>2000000)throw std::runtime_error("Replay stalled");
            cpu.step();
        }
        hash=machine_hash(*bus,cpu.state);
        if(bus->video().frames()!=records_[i].info.frame||hash!=records_[i].info.hash)
            throw std::runtime_error("Replay hash mismatch at frame "+std::to_string(records_[i].info.frame));
    }
    return {std::move(bus),cpu.state,hash};
}
std::optional<RestoredState> Timeline::seek(uint64_t frame) {
    if(empty()||frame<first()||frame>last()){status_="Frame outside recorded history.";return {};}
    try {
        auto index=size_t(frame-first());
        auto restored=reconstruct(index);
        cursor_=index;
        status_="Restored / all replay hashes verified.";
        return restored;
    } catch(const std::exception& e) {
        status_=e.what();return {};
    }
}
std::optional<MemoryChange> Timeline::inspect(uint32_t address,uint8_t width,uint64_t frame) {
    if(empty()||frame<=first()||frame>last()||(width!=1&&width!=2&&width!=4)||address%width) return {};
    auto canonical=canonical_resource_address(address);
    auto region=canonical>>24;
    if(region!=2 && region!=3 && region!=5 && region!=6 && region!=7) return {};
    try {
        auto index=size_t(frame-first());
        auto previous=reconstruct(index-1);
        auto& bus=*previous.bus;
        Cpu cpu(bus);cpu.state=previous.cpu;
        struct Watch final:TraceSink {
            Bus& bus;MemoryChange result;uint8_t width;
            Watch(Bus& b,uint32_t address,uint8_t w,uint64_t f):bus(b),width(w) {
                result.address=address;result.frame=f;result.before=result.after=b.peek(address,w);
            }
            void on_access(const AccessEvent& e) override {
                if(e.kind!=AccessKind::write)return;
                auto a=canonical_resource_address(e.address);
                unsigned count=e.width;
                if(count==1&&a>=palette_base&&a<rom_base){a&=~1u;count=2;}
                if(a>=result.address+width || uint64_t(a)+count<=result.address)return;
                ++result.writes;
                auto value=bus.peek(result.address,width);
                if(value==result.after)return;
                result.after=value;
                ++result.changes;result.writer_pc=e.pc;result.cycle=e.cycle;result.dma_channel=e.dma_channel;
            }
        } watch(bus,canonical,width,frame);
        bus.set_trace(&watch);
        bus.set_keys(records_[index].info.keys);
        unsigned steps=0;
        while(bus.video().frames()<frame) {
            if(++steps>2000000)throw std::runtime_error("Memory replay stalled");
            cpu.step();
        }
        bus.set_trace(nullptr);
        if(machine_hash(bus,cpu.state)!=records_[index].info.hash || bus.peek(canonical,width)!=watch.result.after)
            throw std::runtime_error("Memory replay hash mismatch");
        return watch.result;
    } catch(const std::exception& e) {
        status_=e.what();return {};
    }
}
std::vector<Timeline::FrameInfo> Timeline::frames()const {
    std::vector<FrameInfo> result;result.reserve(records_.size());
    for(const auto& r:records_)result.push_back(r.info);
    return result;
}
} // namespace retro
