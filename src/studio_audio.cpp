#include "internal/studio_audio.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace retro {
namespace {
static_assert(sizeof(PcmFrame) == 2 * sizeof(int16_t));
constexpr int queue_limit = PcmFrame::sample_rate * sizeof(PcmFrame) / 10; // 100 ms
constexpr int prebuffer_bytes = PcmFrame::sample_rate * sizeof(PcmFrame) * 40 / 1000;
constexpr int low_water_bytes = PcmFrame::sample_rate * sizeof(PcmFrame) / 1000;
}
StudioAudio::StudioAudio(bool enabled) {
    if (!enabled)
        return;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        SDL_AudioSpec spec{};
        spec.format = SDL_AUDIO_S16;
        spec.channels = 2;
        spec.freq = PcmFrame::sample_rate;
        stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    }
    if (!stream_)
        std::cerr << "Audio unavailable: " << SDL_GetError() << '\n';
}
StudioAudio::~StudioAudio() {
    if (stream_)
        SDL_DestroyAudioStream(stream_);
}
void StudioAudio::fail(Bus& bus) {
    std::cerr << "Audio stream: " << SDL_GetError() << '\n';
    if (stream_)
        SDL_DestroyAudioStream(stream_);
    stream_ = nullptr;
    active_ = playing_ = previewing_ = looping_ = false;
    preview_frames_.clear();
    bus.set_pcm_capture(false);
}
void StudioAudio::reset(Bus& bus) {
    bus.set_pcm_capture(false);
    filter_.reset();
    source_filter_.reset();
    filtered_.clear();
    cleaned_.clear();
    active_ = playing_ = previewing_ = looping_ = false;
    preview_frames_.clear();
    if (stream_ && (!SDL_PauseAudioStreamDevice(stream_) || !SDL_ClearAudioStream(stream_)))
        fail(bus);
}
void StudioAudio::update(Bus& bus, bool play) {
    play = play && available();
    if (play == active_)
        return;
    if (!play) {
        reset(bus);
        return;
    }
    stop_preview();
    if (!SDL_ClearAudioStream(stream_)) {
        fail(bus);
        return;
    }
    bus.set_pcm_capture(true);
    active_ = true;
}
void StudioAudio::stop_preview() {
    if (!previewing_ || !stream_) return;
    SDL_PauseAudioStreamDevice(stream_);
    SDL_ClearAudioStream(stream_);
    previewing_ = looping_ = false;
    preview_frames_.clear();
}
bool StudioAudio::preview(std::span<const PcmFrame> frames, bool loop) {
    if (!stream_ || active_ || frames.empty()) return false;
    stop_preview();
    PlaybackFilter filter;
    std::vector<PcmFrame> output;
    output.reserve(frames.size());
    for(auto frame:frames) output.push_back(filter.process(frame));
    if(loop && output.size()*sizeof(PcmFrame)<unsigned(prebuffer_bytes)) {
        auto original=output;
        while(output.size()*sizeof(PcmFrame)<unsigned(prebuffer_bytes))
            output.insert(output.end(),original.begin(),original.end());
    }
    if(!SDL_ClearAudioStream(stream_) ||
       !SDL_PutAudioStreamData(stream_,output.data(),int(output.size()*sizeof(PcmFrame))) ||
       !SDL_ResumeAudioStreamDevice(stream_)) {
        SDL_PauseAudioStreamDevice(stream_);
        SDL_ClearAudioStream(stream_);
        return false;
    }
    previewing_=true;
    looping_=loop;
    if(loop) preview_frames_=std::move(output);
    return true;
}
void StudioAudio::tick_preview() {
    if(!previewing_ || !stream_) return;
    int queued=SDL_GetAudioStreamQueued(stream_);
    if(queued<0 || (!looping_ && queued==0)){stop_preview();return;}
    if(looping_ && queued<prebuffer_bytes && !preview_frames_.empty()) {
        if(!SDL_PutAudioStreamData(stream_,preview_frames_.data(),int(preview_frames_.size()*sizeof(PcmFrame))))
            stop_preview();
    }
}
unsigned StudioAudio::submit(Bus& bus) {
    if (!active_ || !stream_)
        return 0;
    auto frames = bus.pcm_frames();
    if (bus.dropped_pcm_frames()) {
        // A dropped window contains old frames. Skip it rather than playing
        // late data or silently treating missing PCM as continuous sound.
        bus.clear_pcm_frames();
        filter_.reset();
        source_filter_.reset();
        filtered_.clear();
        cleaned_.clear();
        playing_ = false;
        if (!SDL_PauseAudioStreamDevice(stream_) || !SDL_ClearAudioStream(stream_))
            fail(bus);
        return 0;
    }
    if (frames.empty())
        return 0;
    constexpr unsigned max_frames = queue_limit / sizeof(PcmFrame);
    if (frames.size() > max_frames)
        frames = frames.last(max_frames);
    int queued = SDL_GetAudioStreamQueued(stream_);
    int bytes = int(frames.size_bytes());
    if (queued < 0) {
        fail(bus);
        return 0;
    }
    // SDL pulls audio in blocks independently of video. Start with a small
    // cushion and re-prime after starvation instead of playing one frame
    // immediately followed by silence. A full queue is stale, not a buffer
    // to keep growing indefinitely.
    if (queued + bytes > queue_limit || (playing_ && queued <= low_water_bytes)) {
        if (!SDL_PauseAudioStreamDevice(stream_) || !SDL_ClearAudioStream(stream_)) {
            fail(bus);
            return 0;
        }
        if (playing_ && queued <= low_water_bytes)
            ++underruns_;
        playing_ = false;
        filter_.reset();
        source_filter_.reset();
        queued = 0;
    }
    filtered_.resize(frames.size());
    std::transform(frames.begin(), frames.end(), filtered_.begin(),
                   [&](PcmFrame sample) { return filter_.process(sample); });
    source_filter_.set_source_rate(bus.psg_audible()?0:bus.direct_sound_rate());
    cleaned_.resize(frames.size());
    std::transform(filtered_.begin(), filtered_.end(), cleaned_.begin(),
                   [&](PcmFrame sample) { return source_filter_.process(sample); });
    // Keep all filter states warm in raw mode for immediate comparison.
    const PcmFrame* output = filter_mode_ == 0 ? cleaned_.data()
                             : filter_mode_ == 1 ? filtered_.data() : frames.data();
    if (!SDL_PutAudioStreamData(stream_, output, bytes)) {
        fail(bus);
        return 0;
    }
    if (!playing_ && queued + bytes >= prebuffer_bytes) {
        if (!SDL_ResumeAudioStreamDevice(stream_)) {
            fail(bus);
            return 0;
        }
        playing_ = true;
    }
    unsigned submitted = frames.size();
    bus.clear_pcm_frames();
    return submitted;
}

void studio_audio_test(bool audible) {
    StudioAudio output;
    if (std::string_view(output.filter_name()) != "filter")
        throw std::runtime_error("The preferred default must be filter");
    if (!output.available())
        throw std::runtime_error("Cannot open SDL audio device");
    Bus bus({0, 0, 0, 0});
    auto write = [&](unsigned offset, uint32_t value, uint8_t width) {
        bus.write(io_base + offset, width, value, 0, 0);
    };
    write(0x84, 0x80, 2);
    write(0x82, 0x0304, 2); // A, both stereo sides, full gain.
    write(0x100, 0x0080f800, 4); // 8192 Hz Direct Sound timer.
    output.update(bus, true);
    if (!audible && !SDL_AudioStreamDevicePaused(output.stream_))
        throw std::runtime_error("Audio device resumed before PCM prebuffer");
    unsigned produced = 0, sample_index = 0;
    // A brief, quiet, original diagnostic square-wave (not game music).
    // Feed the emulated FIFO in groups of four bytes.
    for (unsigned chunk = 0; chunk < (audible ? 12u : 3u); ++chunk) {
        for (unsigned word = 0; word < 32; ++word) {
            uint32_t value = 0;
            for (unsigned byte = 0; byte < 4; ++byte, ++sample_index) {
                int8_t sample = (sample_index % 20 < 10) ? 32 : -32;
                value |= uint32_t(uint8_t(sample)) << (8 * byte);
            }
            write(0xa0, value, 4);
            bus.advance(4 * 2048 - 1);
        }
        if (!std::any_of(bus.pcm_frames().begin(), bus.pcm_frames().end(),
                         [](auto frame) { return frame.left || frame.right; }))
            throw std::runtime_error("No nonzero PCM from the emulated FIFO");
        auto count = output.submit(bus);
        if (!count || !output.active() || !bus.pcm_frames().empty())
            throw std::runtime_error("SDL PCM submission failed");
        produced += count;
        if (!std::any_of(output.filtered_.begin(), output.filtered_.end(),
                         [](auto frame) { return frame.left || frame.right; }))
            throw std::runtime_error("Playback filter silenced the diagnostic");
        if (!audible && SDL_AudioStreamDevicePaused(output.stream_) != (chunk < 2))
            throw std::runtime_error("Audio prebuffer threshold not respected");
        if (audible)
            SDL_Delay(16);
    }
    if (audible)
        SDL_Delay(120);
    else {
        // Force a producer stall; the device must wait for a new buffer
        // instead of instantly resuming with one PCM frame.
        auto deadline = SDL_GetTicks() + 1000;
        while (SDL_GetAudioStreamQueued(output.stream_) > low_water_bytes && SDL_GetTicks() < deadline)
            SDL_Delay(5);
        if (SDL_GetAudioStreamQueued(output.stream_) > low_water_bytes)
            throw std::runtime_error("Dummy audio device did not drain");
        bus.advance(512);
        if (output.submit(bus) != 1 || !SDL_AudioStreamDevicePaused(output.stream_) ||
            !output.buffering() || output.underruns() != 1)
            throw std::runtime_error("Audio starvation did not re-prime");
    }
    output.reset(bus);
    output.toggle_filter();
    if (std::string_view(output.filter_name()) != "raw")
        throw std::runtime_error("Raw playback toggle failed");
    output.toggle_filter();
    if (std::string_view(output.filter_name()) != "clean")
        throw std::runtime_error("Clean playback toggle failed");
    output.toggle_filter();
    if (std::string_view(output.filter_name()) != "filter")
        throw std::runtime_error("Preferred filter toggle failed");
    bus.advance(512);
    if (output.active() || !bus.pcm_frames().empty())
        throw std::runtime_error("Audio did not stop on reset");
    if (!audible) {
        const std::array<PcmFrame,4> clip{{{500,-500},{-500,500},{300,-300},{-300,300}}};
        if (!output.preview(clip) || !output.previewing_)
            throw std::runtime_error("Audio clip preview failed");
        output.stop_preview();
        if (output.previewing_) throw std::runtime_error("Preview did not stop");
        output.update(bus, true);
        bus.advance(512);
        if (!output.active() || output.submit(bus) != 1)
            throw std::runtime_error("Audio did not resume");
        output.reset(bus);
    }
    std::cout << "SDL audio test: " << produced << " stereo PCM frames submitted\n";
}
} // namespace retro
