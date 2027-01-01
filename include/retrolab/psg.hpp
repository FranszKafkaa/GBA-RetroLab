#pragma once
#include <array>
#include <cstdint>

namespace retro {
// Four legacy GBA waveform channels. All phase/timer state is absolute on
// the emulated clock and copyable with Bus; host playback is not a concern.
class Psg {
  public:
    void master(bool enabled, uint64_t cycle);
    void write(unsigned offset,uint16_t value,uint16_t mask,uint64_t cycle);
    uint16_t read(unsigned offset,uint64_t cycle) const;
    unsigned active_mask(uint64_t cycle) const;
    bool audible(uint64_t cycle) const;
    uint64_t state_hash() const;
    std::array<int,2> mix(uint64_t cycle,unsigned ratio); // left, right, signed DAC units
  private:
    struct Channel {
        uint64_t edge{};
        unsigned length{},volume{},envelope_counter{},phase{},frequency{};
        uint16_t lfsr{0x7fff};
        bool enabled{};
    };
    std::array<Channel,4> channels_{};
    std::array<uint16_t,17> regs_{};
    std::array<std::array<uint8_t,16>,2> wave_{};
    uint64_t time_{},sequence_edge_{};
    unsigned sequence_step_{},sweep_shadow_{},sweep_counter_{};
    bool powered_{},sweep_enabled_{},sweep_negated_{};
    uint16_t reg(unsigned offset) const {return regs_[(offset-0x60)/2];}
    uint16_t& reg(unsigned offset){return regs_[(offset-0x60)/2];}
    unsigned period(unsigned channel) const;
    unsigned playback_bank() const;
    unsigned flags() const;
    int sample(unsigned channel) const;
    void advance(uint64_t cycle);
    void oscillators(uint64_t cycle);
    void sequencer();
    void trigger(unsigned channel);
    int swept_frequency();
};
} // namespace retro
