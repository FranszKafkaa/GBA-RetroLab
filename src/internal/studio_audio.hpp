#pragma once
#include "retrolab/core.hpp"
#include <SDL3/SDL.h>

namespace retro {
// Owns the host stream; the core only sees an emulated PCM buffer.
class StudioAudio {
    SDL_AudioStream* stream_{};
    bool active_{}, playing_{}, previewing_{}, looping_{};
    std::vector<PcmFrame> preview_frames_;
    unsigned filter_mode_{1}; // clean, filter (default), raw
    unsigned underruns_{};
    PlaybackFilter filter_;
    SourceFilter source_filter_;
    std::vector<PcmFrame> filtered_, cleaned_;
    void fail(Bus& bus);
    friend void studio_audio_test(bool audible);

  public:
    explicit StudioAudio(bool enabled = true);
    ~StudioAudio();
    StudioAudio(const StudioAudio&) = delete;
    StudioAudio& operator=(const StudioAudio&) = delete;
    bool available() const { return stream_ != nullptr; }
    bool active() const { return active_; }
    bool previewing() const {return previewing_;}
    bool buffering() const { return active_ && !playing_; }
    unsigned underruns() const { return underruns_; }
    const char* filter_name() const {
        constexpr const char* names[]{"clean", "filter", "raw"};
        return names[filter_mode_];
    }
    void toggle_filter() { filter_mode_ = (filter_mode_ + 1) % 3; }
    void update(Bus& bus, bool play);
    void reset(Bus& bus);
    unsigned submit(Bus& bus);
    bool preview(std::span<const PcmFrame>, bool loop = false);
    void tick_preview();
    void stop_preview();
};
// Actual playback path with original diagnostic samples, no game ROM.
void studio_audio_test(bool audible);
} // namespace retro
