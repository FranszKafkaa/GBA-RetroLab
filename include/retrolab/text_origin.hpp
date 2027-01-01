#pragma once
#include "retrolab/text_lab.hpp"
#include <deque>
#include <atomic>
#include <memory>
#include <string>

namespace retro {
enum class TextEncoding { ascii, utf16le };
struct TextCandidate {
    uint32_t address{};
    TextEncoding encoding{};
    std::string context;
    bool context_match{};
};
std::vector<TextCandidate> find_text_sources(const Bus&, std::string_view word,
                                            std::string_view previous={}, std::string_view next={});
struct RasterTextEvidence {
    uint32_t source{},destination{},length{};
    unsigned match_percent{};
};
std::optional<RasterTextEvidence> find_pre_rendered_text(const Bus&,
    std::span<const DecompressionEvent>,TextBounds);
struct TextCheckpoint {
    std::shared_ptr<const Bus> bus;
    CpuState cpu;
    uint64_t frame{};
};
struct TextFrameInput { uint64_t frame{}; uint16_t keys{}; };
class TextHistory {
  public:
    static constexpr unsigned window=180, interval=30;
    void remember(const Bus&,const CpuState&,uint16_t keys);
    void clear() { checkpoints_.clear(); inputs_.clear(); }
    const std::deque<TextCheckpoint>& checkpoints()const{return checkpoints_;}
    const std::deque<TextFrameInput>& inputs()const{return inputs_;}
  private:
    std::deque<TextCheckpoint> checkpoints_;
    std::deque<TextFrameInput> inputs_;
};
struct TextReplayResult {
    std::unique_ptr<Bus> preview;
    CpuState cpu;
    TextCandidate candidate;
    uint32_t read_pc{};
    unsigned inside{},outside{};
    std::string status;
};
TextReplayResult replay_text_source(const TextHistory&, const Bus&, const CpuState&,
                                    TextCandidate,std::string_view original,
                                    std::string_view replacement,TextBounds, const std::atomic_bool* cancel=nullptr);
} // namespace retro
