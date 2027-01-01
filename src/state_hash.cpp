#include "retrolab/core.hpp"
#include "internal/state_hash.hpp"

namespace retro {
uint64_t CpuState::state_hash() const {
    StateHasher h;
    h.range(r);h.add(cpsr);
    for(const auto& bank:sp_lr)h.range(bank);
    h.range(alternate_high);h.range(saved);
    h.fields(instructions,bios_wait_pc,bios_wait_mask,bios_wait_irq_disabled);
    return h.finish();
}
uint64_t Video::state_hash() const {
    StateHasher h;
    h.range(front_);h.range(back_);h.range(sides_);h.range(next_sides_);
    h.fields(advance2_,frames_);
    h.range(palette_);h.range(oam_);h.range(vram_);h.range(regs_);h.range(origin_);
    // Pixel provenance is optional observer data, never consumed by PPU.
    return h.finish();
}
uint64_t Psg::state_hash() const {
    StateHasher h;
    for(const auto& c:channels_)
        h.fields(c.edge,c.length,c.volume,c.envelope_counter,c.phase,c.frequency,c.lfsr,c.enabled);
    h.range(regs_);for(const auto& bank:wave_)h.range(bank);
    h.fields(time_,sequence_edge_,sequence_step_,sweep_shadow_,sweep_counter_,
             powered_,sweep_enabled_,sweep_negated_);
    return h.finish();
}
uint64_t Bus::state_hash() const {
    StateHasher h;
    h.fields(rom_hash_,uint64_t(rom_->size()));
    h.range(ewram_);h.range(iwram_);h.range(sram_);
    h.range(eeprom_.data);h.fields(eeprom_.bits,eeprom_.address,eeprom_.command,eeprom_.position,eeprom_.response);
    h.fields(video_.state_hash(),keys_,key_control_);
    h.range(vectors_);h.fields(vector_latch_,last_fetch_value_,last_fetch_width_);
    for(const auto& f:fifo_){h.range(f.bytes);h.fields(f.head,f.size,f.sample);}
    h.fields(sound_control_,sound_master_,psg_.state_hash());
    h.range(link_regs_);h.range(sound_regs_);
    h.fields(prefetch_.address,prefetch_.words,prefetch_.phase);
    h.fields(next_pwm_cycle_,previous_pwm_cycle_,pwm_sum_left_,pwm_sum_right_,pwm_weight_);
    for(const auto& t:timers_)h.fields(t.reload,t.count,t.control,t.phase);
    for(const auto& d:dma_)h.fields(d.source,d.dest,d.from,d.to,d.count,d.control,d.remaining,d.pending,d.running);
    h.fields(ie_,flags_,ime_,wait_,display_,status_,cycles_,next_address_,sequential_,active_);
    // No trace pointer, capture flags, host filter, dropped counters or
    // capture buffers. They cannot affect emulated execution.
    return h.finish();
}
} // namespace retro
