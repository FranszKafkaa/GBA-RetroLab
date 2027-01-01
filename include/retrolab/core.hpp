#pragma once
#include "retrolab/audio.hpp"
#include "retrolab/psg.hpp"
#include "retrolab/video.hpp"
#include <array>
#include <memory>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace retro {
inline constexpr uint32_t rom_base = 0x08000000;
inline constexpr uint32_t ewram_base = 0x02000000;
inline constexpr uint32_t iwram_base = 0x03000000;

inline constexpr uint32_t io_base = 0x04000000;
enum class AccessKind { fetch, read, write };
struct AccessEvent {
    uint64_t instruction;
    uint32_t pc, address, value;
    uint8_t width; // bytes
    AccessKind kind;
    uint64_t cycle{};
    int dma_channel{-1};
};
struct DecompressionEvent {
    uint32_t source{}, destination{}, length{}, pc{};
    uint64_t cycle{};
};
enum class ResourceTransferKind : uint8_t { dma, bios_copy, bios_fill, lz77, cpu_copy };
struct ResourceTransfer {
    uint32_t source{}, destination{}, pc{};
    uint64_t cycle{};
    uint8_t width{};
    ResourceTransferKind kind{};
};
struct CpuMemoryTransfer {
    uint32_t address{}, pc{}, value{}, cpsr{};
    uint64_t instruction{}, cycle{};
    uint8_t reg{}, width{};
    bool load{};
};
struct TraceSink {
    virtual ~TraceSink() = default;
    virtual void on_access(const AccessEvent&) = 0;
    virtual void on_decompression(const DecompressionEvent&) {}
    virtual void on_resource_transfer(const ResourceTransfer&) {}
    virtual void on_cpu_memory(const CpuMemoryTransfer&) {}
    virtual void on_debug_patch(uint32_t, uint32_t) {}
};
class Bus {

  public:
    void note_cpu_memory(uint32_t address,uint32_t pc,uint32_t value,uint32_t cpsr,
                         uint64_t instruction,uint8_t reg,uint8_t width,bool load) {
        if(trace_ && !serial(address))
            trace_->on_cpu_memory({address,pc,value,cpsr,instruction,cycles_,reg,width,load});
    }
    void note_resource_transfer(uint32_t source, uint32_t destination, uint8_t width,
                                ResourceTransferKind kind, uint32_t pc) {
        if(trace_ && !(width==2 && serial(source)))
            trace_->on_resource_transfer({source,destination,pc,cycles_,width,kind});
    }
    void note_decompression(const DecompressionEvent& event) {if(trace_)trace_->on_decompression(event);}
    void set_trace(TraceSink* trace) {
        trace_ = trace;
    }
    unsigned rom_size() const {
        return rom_->size();
    }
    void set_pixel_capture(bool enabled) { video_.set_pixel_capture(enabled); }
    const Video& video() const {
        return video_;
    }
    void set_keys(uint16_t pressed);
    bool has_vectors() const {
        return !vectors_.empty();
    }
    void map_vectors(std::vector<uint8_t> image);
    uint64_t state_hash() const;
    uint64_t cycles() const {
        return cycles_;
    }
    void advance(uint32_t clocks);
    bool irq_pending() const {
        return ime_ && (ie_ & flags_);
    }
    void request_irq(uint16_t sources) {
        flags_ |= sources & 0x3fff;
    }
    void service_dma(uint32_t pc, uint64_t instruction);
    void break_sequence() {
        sequential_ = false;
        prefetch_ = {};
    }
    void gamepak_drq();
    unsigned fifo_level(unsigned index) const {
        return fifo_.at(index).size;
    }
    uint8_t fifo_sample(unsigned index) const {
        return fifo_.at(index).sample;
    }
    bool psg_audible() const {return psg_.audible(cycles_);}
    unsigned direct_sound_rate() const; // highest routed active FIFO timer rate
    // Optional observation buffer; capture never changes emulated state.
    void set_direct_sound_capture(bool enabled);
    void clear_direct_sound_events();
    std::span<const DirectSoundEvent> direct_sound_events() const {
        return direct_sound_events_;
    }
    uint64_t dropped_direct_sound_events() const {
        return dropped_direct_sound_events_;
    }
    void set_pcm_capture(bool enabled);
    bool pcm_capture() const { return pcm_capture_; }
    bool direct_sound_capture() const { return direct_sound_capture_; }
    void clear_pcm_frames();
    std::span<const PcmFrame> pcm_frames() const {
        return pcm_frames_;
    }
    uint64_t dropped_pcm_frames() const {
        return dropped_pcm_frames_;
    }
    explicit Bus(std::vector<uint8_t> rom, TraceSink* trace = nullptr);
    uint32_t read(uint32_t address, uint8_t width, AccessKind kind, uint32_t pc,
                  uint64_t instruction);
    void write(uint32_t address, uint8_t width, uint32_t value, uint32_t pc, uint64_t instruction);
    // Debugger experiments can change RAM without advancing emulated time.
    void patch_ram(uint32_t address, uint8_t width, uint32_t value);
    std::span<const uint8_t> text_region(uint32_t base) const;
    bool patch_rom(uint32_t address,std::span<const uint8_t> bytes);
    void patch_video_halfword(uint32_t address, uint16_t value);
    [[nodiscard]] uint32_t peek(uint32_t address, uint8_t width) const;

  private:
    std::shared_ptr<const std::vector<uint8_t>> rom_;
    uint64_t rom_hash_{};
    std::vector<uint8_t> ewram_, iwram_, sram_;
    TraceSink* trace_;
    struct Eeprom {
        std::vector<uint8_t> data;
        unsigned bits{}, address{}, command{}, position{}, response{};
        void begin(unsigned length);
        void send(unsigned value);
        unsigned peek() const;
    } eeprom_;
    bool serial(uint32_t address) const;
    Video video_;
    uint16_t keys_{}, key_control_{};
    std::vector<uint8_t> vectors_;
    uint32_t vector_latch_{};
    uint32_t last_fetch_value_{};
    uint8_t last_fetch_width_{4};
    uint32_t open_bus_word(uint32_t pc) const;
    struct Timer {
        uint16_t reload{}, count{}, control{};
        unsigned phase{};
    };
    struct Dma {
        uint32_t source{}, dest{}, from{}, to{};
        uint16_t count{}, control{};
        unsigned remaining{};
        bool pending{}, running{};
    };
    struct Fifo {
        std::array<uint8_t, 32> bytes{};
        unsigned head{}, size{};
        uint8_t sample{};
    };
    std::array<Fifo, 2> fifo_{};
    uint16_t sound_control_{}, sound_master_{};
    Psg psg_;
    std::array<uint16_t, 24> link_regs_{};
    std::array<uint16_t, 32> sound_regs_{};
    struct Prefetch {
        uint32_t address{};
        unsigned words{}, phase{};
    } prefetch_;
    bool direct_sound_capture_{};
    std::vector<DirectSoundEvent> direct_sound_events_;
    uint64_t dropped_direct_sound_events_{};
    bool pcm_capture_{};
    std::vector<PcmFrame> pcm_frames_;
    uint64_t next_pwm_cycle_{}, previous_pwm_cycle_{}, dropped_pcm_frames_{};
    int32_t pwm_sum_left_{}, pwm_sum_right_{};
    unsigned pwm_weight_{};
    uint16_t sound_bias() const { return sound_regs_[(0x88 - 0x60) / 2]; }
    unsigned pwm_period() const { return PcmFrame::cycles_per_frame >> (sound_bias() >> 14); }
    void schedule_pwm();
    void clock_pwm(uint64_t cycle);
    void clock_fifo(unsigned timer, unsigned overflows, uint64_t cycle);
    void run_dma(int channel, uint32_t pc, uint64_t instruction);
    std::array<Timer, 4> timers_{};
    std::array<Dma, 4> dma_{};
    uint16_t ie_{}, flags_{}, ime_{}, wait_{}, display_{0x80}, status_{};
    uint64_t cycles_{};
    uint32_t next_address_{};
    bool sequential_{};
    int active_{-1};
    uint16_t read_io(uint32_t offset) const;
    void write_io(uint32_t offset, uint16_t value, uint16_t mask);
    void charge(uint32_t address, uint8_t width, bool fetch = false);
    void tick_timers(unsigned clocks);
    void trigger(unsigned timing);
    [[nodiscard]] std::span<const uint8_t> readable(uint32_t address, uint8_t width) const;
    [[nodiscard]] std::span<uint8_t> writable(uint32_t address, uint8_t width);
};

enum class Op {
    unknown,
    and_,
    eor,
    sub,
    rsb,
    add,
    adc,
    sbc,
    rsc,
    tst,
    teq,
    cmp,
    cmn,
    orr,
    mov,
    bic,
    mvn,
    mul,
    mla,
    ldr,
    str,
    branch,
    bx,
    ldm,
    stm,
    bl_hi,
    bl_lo,
    mrs,
    msr,
    umull,
    umlal,
    smull,
    smlal,
    swp,
    swi,
    undef
};
enum class ShiftType { lsl, lsr, asr, ror };
struct Instruction {
    Op op{};
    uint8_t condition{}, rn{}, rd{}, rotation{}, width{4};
    bool set_flags{}, up{}, link{}, thumb{}, register_operand{}, register_shift{};
    uint8_t rm{}, rs{}, shift_amount{}, size{4};
    bool pre{true}, writeback{}, sign{}, special{};
    uint16_t list{};
    ShiftType shift{ShiftType::lsl};
    uint32_t immediate{};
};
Instruction decode_arm(uint32_t raw);
Instruction decode_thumb(uint16_t raw);
std::string disassemble(const Instruction& insn);
std::string hex(uint32_t value);
struct CpuState {
    std::array<uint32_t, 16> r{};
    uint32_t cpsr{0x1F}; // System mode, ARM state
    std::array<std::array<uint32_t, 2>, 6> sp_lr{};
    std::array<uint32_t, 5> alternate_high{};
    std::array<uint32_t, 6> saved{};
    uint64_t instructions{};
    uint32_t bios_wait_pc{};
    uint16_t bios_wait_mask{};
    bool bios_wait_irq_disabled{};
    bool operator==(const CpuState&) const = default;
    uint64_t state_hash() const;
};
struct StepResult {
    uint32_t address, raw;
    Instruction insn;
    bool executed;
};
enum class Exception { reset, undefined, swi, prefetch_abort, data_abort, irq, fiq };
class Cpu {
  public:
    explicit Cpu(Bus& bus) : bus_(bus) {
        state.r[15] = rom_base;
    }
    CpuState state;
    StepResult step();
    void exception(Exception cause);
    void set_cpsr(uint32_t value);
    uint32_t& spsr();

  private:
    Bus& bus_;
    uint32_t& user_reg(unsigned index);
    bool bios(unsigned service);
    void transfer(const Instruction& instruction, uint32_t base, uint32_t offset, uint32_t pc,
                  uint64_t sequence, uint32_t& next_pc);
    void block(const Instruction&, uint32_t pc, uint32_t& next);
    [[nodiscard]] bool condition_passed(uint8_t cond) const;
    [[nodiscard]] uint32_t reg(uint8_t index, uint32_t pc) const;
};
std::vector<uint8_t> demo_rom();
struct RomHeader {
    std::string title, game_code, maker_code;
    uint8_t version{}, checksum{}, expected_checksum{}, fixed_byte{};
};
RomHeader inspect_header(std::span<const uint8_t> bytes);
} // namespace retro
