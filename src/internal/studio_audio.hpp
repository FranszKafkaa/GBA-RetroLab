#pragma once
#include "retrolab/core.hpp"
#include <SDL3/SDL.h>

namespace retro {
// Owns the host stream; the core only sees an emulated PCM buffer.
class StudioAudio {
    SDL_AudioStream* stream_{};
    bool active_{}, playing_{};
    unsigned underruns_{};
    void fail(Bus& bus);
    friend void studio_audio_test(bool audible);

  public:
    explicit StudioAudio(bool enabled = true);
    ~StudioAudio();
    StudioAudio(const StudioAudio&) = delete;
    StudioAudio& operator=(const StudioAudio&) = delete;
    bool available() const { return stream_ != nullptr; }
    bool active() const { return active_; }
    bool buffering() const { return active_ && !playing_; }
    unsigned underruns() const { return underruns_; }
    void update(Bus& bus, bool play);
    void reset(Bus& bus);
    unsigned submit(Bus& bus);
};
// Actual playback path with original diagnostic samples, no game ROM.
void studio_audio_test(bool audible);
} // namespace retro
