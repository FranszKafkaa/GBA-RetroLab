#include "retrolab/core.hpp"
#include <iostream>
#include <vector>
#include <cmath>
#include <numbers>

using namespace retro;
namespace {
#define CHECK(x)                                                                                  \
    do {                                                                                          \
        if (!(x))                                                                                 \
            throw std::runtime_error(std::to_string(__LINE__) + " failed " #x);                   \
    } while (false)

void write(Bus& bus, unsigned offset, uint32_t value, uint8_t width = 2) {
    bus.write(io_base + offset, width, value, 0, 0);
}
void start_timer(Bus& bus, unsigned index, uint16_t reload, uint16_t control = 0x80) {
    write(bus, 0x100 + 4 * index, uint32_t(control) << 16 | reload, 4);
}
std::vector<DirectSoundEvent> events(const Bus& bus) {
    auto span = bus.direct_sound_events();
    return {span.begin(), span.end()};
}

void independent_timers_and_chunking() {
    Bus bus({0, 0, 0, 0});
    write(bus, 0x84, 0x80);
    write(bus, 0x82, 0x7300); // A uses timer 0; B uses timer 1.
    write(bus, 0xa0, 0x7f80ff01, 4);
    write(bus, 0xa4, 0x040302fe, 4);
    start_timer(bus, 0, 65536 - 64);
    uint64_t start_a = bus.cycles();
    start_timer(bus, 1, 65536 - 96);
    uint64_t start_b = bus.cycles();
    bus.set_direct_sound_capture(true);
    Bus fine = bus;
    Bus silent = bus;
    silent.set_direct_sound_capture(false);
    bus.advance(400);
    for (int i = 0; i < 400; ++i)
        fine.advance(1);
    silent.advance(400);
    CHECK(events(bus) == events(fine));
    CHECK(silent.direct_sound_events().empty());
    const int values_a[]{1, -1, -128, 127, 127, 127};
    const int values_b[]{-2, 2, 3, 4};
    unsigned counts[2]{};
    uint64_t last_cycle = 0;
    for (const auto& e : bus.direct_sound_events()) {
        CHECK(e.cycle >= last_cycle);
        last_cycle = e.cycle;
        CHECK(e.channel < 2 && e.timer == e.channel);
        unsigned n = counts[e.channel]++;
        CHECK(n < (e.channel ? 4u : 6u));
        CHECK(e.cycle == (e.channel ? start_b + 96 * (n + 1) : start_a + 64 * (n + 1)));
        CHECK(e.sample == (e.channel ? values_b[n] : values_a[n]));
        CHECK(e.underflow == (n >= 4));
        CHECK(e.fifo_level == (n < 4 ? 3 - n : 0));
        CHECK(!e.refill_requested);
    }
    CHECK(counts[0] == 6 && counts[1] == 4);
    CHECK(bus.fifo_sample(0) == silent.fifo_sample(0) && bus.fifo_level(0) == silent.fifo_level(0));
    CHECK(bus.fifo_sample(1) == silent.fifo_sample(1) && bus.fifo_level(1) == silent.fifo_level(1));
    CHECK(bus.cycles() == silent.cycles());
}

void cascaded_timer_and_master() {
    Bus bus({0, 0, 0, 0});
    write(bus, 0x84, 0x80);
    write(bus, 0x82, 0x4400); // both FIFOs use cascaded timer 1.
    write(bus, 0xa0, 0x04030201, 4);
    write(bus, 0xa4, 0x807f00ff, 4);
    start_timer(bus, 1, 65536 - 2, 0x84);
    start_timer(bus, 0, 65536 - 3, 0x81); // /64 -> overflow every 192 cycles.
    uint64_t start = bus.cycles();
    bus.set_direct_sound_capture(true);
    bus.advance(100); // leave the prescaler partially advanced.
    CHECK(bus.direct_sound_events().empty());
    bus.advance(668); // 2 cascaded overflows, A and B simultaneously.
    const auto e = events(bus);
    CHECK(e.size() == 4);
    for (unsigned i = 0; i < e.size(); ++i) {
        CHECK(e[i].cycle == start + 384 * (1 + i / 2));
        CHECK(e[i].timer == 1 && e[i].channel == i % 2);
    }
    CHECK(e[0].sample == 1 && e[1].sample == -1 && e[2].sample == 2 && e[3].sample == 0);
    write(bus, 0x84, 0);
    bus.advance(1000);
    CHECK(events(bus) == e); // no new timer-driven samples while disabled.
    write(bus, 0x82, 0xcc00); // reset A and B; keep timer 1 selected.
    CHECK(bus.fifo_level(0) == 0 && bus.fifo_level(1) == 0);
    CHECK(bus.fifo_sample(0) == 0 && bus.fifo_sample(1) == 0);
}

void simultaneous_timer_order() {
    Bus bus({0, 0, 0, 0});
    write(bus, 0x84, 0x80);
    write(bus, 0x82, 0x4000); // A uses timer 0 and B cascaded timer 1.
    write(bus, 0xa0, 0x04030201, 4);
    write(bus, 0xa4, 0x08070605, 4);
    start_timer(bus, 1, 65536 - 2, 0x84);
    start_timer(bus, 0, 65536 - 3);
    uint64_t start = bus.cycles();
    bus.set_direct_sound_capture(true);
    bus.advance(12);
    const auto e = events(bus);
    CHECK(e.size() == 6);
    const unsigned offsets[]{3, 6, 6, 9, 12, 12};
    const unsigned channels[]{0, 0, 1, 0, 0, 1};
    const int values[]{1, 2, 5, 3, 4, 6};
    for (unsigned i = 0; i < e.size(); ++i) {
        CHECK(e[i].cycle == start + offsets[i]);
        CHECK(e[i].channel == channels[i] && e[i].timer == channels[i]);
        CHECK(e[i].sample == values[i] && !e[i].underflow);
    }
}

void dma_refill_threshold() {
    Bus bus({0, 0, 0, 0});
    write(bus, 0x84, 0x80);
    write(bus, 0x82, 0x4000); // timer 0 for FIFO A only.
    for (unsigned i = 0; i < 8; ++i)
        write(bus, 0xa0, 0x04030201, 4);
    for (unsigned i = 0; i < 4; ++i)
        bus.patch_ram(iwram_base + i * 4, 4, 0x08070605);
    write(bus, 0xbc, iwram_base, 4);
    write(bus, 0xc0, io_base + 0xa0, 4);
    write(bus, 0xc4, 0xb2000001, 4); // DMA1 repeat, special FIFO mode.
    start_timer(bus, 0, 65536 - 128);
    uint64_t start = bus.cycles();
    bus.set_direct_sound_capture(true);
    bus.advance(15 * 128);
    CHECK(bus.fifo_level(0) == 17);
    CHECK(!bus.direct_sound_events().back().refill_requested);
    bus.advance(128);
    auto request = bus.direct_sound_events().back();
    CHECK(request.cycle == start + 16 * 128 && request.fifo_level == 16 && request.refill_requested);
    // Delay service by one sample; a pending DMA is not requested twice.
    bus.advance(128);
    CHECK(bus.fifo_level(0) == 15 && !bus.direct_sound_events().back().refill_requested);
    bus.service_dma(0, 0);
    CHECK(bus.fifo_level(0) == 31);
    CHECK(bus.direct_sound_events().size() == 17);
    bus.advance(16 * 128 - (bus.cycles() - request.cycle));
    CHECK(bus.direct_sound_events().back().refill_requested);
    CHECK(bus.fifo_level(0) == 16);
}

void bounded_capture_and_snapshot() {
    Bus bus({0, 0, 0, 0});
    write(bus, 0x84, 0x80);
    write(bus, 0x82, 0x4000);
    start_timer(bus, 0, 65535);
    bus.set_direct_sound_capture(true);
    bus.advance(4);
    CHECK(bus.direct_sound_events().size() == 4);
    Bus copy = bus;
    copy.set_direct_sound_capture(false);
    copy.advance(20);
    CHECK(copy.direct_sound_events().empty());
    CHECK(bus.direct_sound_events().size() == 4);
    bus.advance(DirectSoundEvent::capture_limit);
    CHECK(bus.direct_sound_events().size() == DirectSoundEvent::capture_limit);
    CHECK(bus.dropped_direct_sound_events() == 4);
    bus.clear_direct_sound_events();
    CHECK(bus.direct_sound_events().empty() && bus.dropped_direct_sound_events() == 0);
    bus.advance(1);
    CHECK(bus.direct_sound_events().size() == 1);
}
// The fixed host PCM grid is one frame per 512 emulated clocks. Routing
// and gain changes take effect at their MMIO write, not the end of a frame.
std::vector<PcmFrame> pcm(const Bus& bus) {
    auto samples = bus.pcm_frames();
    return {samples.begin(), samples.end()};
}
void mixer_routing_and_timing() {
    Bus bus({0, 0, 0, 0});
    write(bus, 0x84, 0x80);
    // A full gain left, B half gain right; both using timer 0.
    write(bus, 0x82, 0x1204);
    write(bus, 0xa0, 0x80808080, 4);
    write(bus, 0xa4, 0x7f7f7f7f, 4);
    start_timer(bus, 0, 65536 - 128);
    bus.set_pcm_capture(true);
    Bus fine = bus;
    bus.advance(2048);
    for (unsigned i = 0; i < 2048; ++i)
        fine.advance(1);
    CHECK(pcm(bus) == pcm(fine));
    CHECK(bus.pcm_frames().size() == 4);
    for (const auto& frame : bus.pcm_frames()) {
        CHECK(frame.left == -16384 && frame.right == 8064);
    }
    bus.clear_pcm_frames();
    // Route both at full gain to both sides; A=-128 and B=127 -> -128.
    write(bus, 0x82, 0x330c);
    bus.advance(512);
    CHECK(bus.pcm_frames().size() == 1);
    CHECK(bus.pcm_frames().front() == (PcmFrame{-128, -128}));
    bus.clear_pcm_frames();
    write(bus, 0x84, 0);
    bus.advance(1024);
    CHECK(bus.pcm_frames().size() == 2);
    for (auto frame : bus.pcm_frames())
        CHECK(frame == PcmFrame{});
    // Snapshot capture is isolated, and disabling it doesn't change time.
    Bus copy = bus;
    copy.set_pcm_capture(false);
    copy.advance(1024);
    CHECK(copy.pcm_frames().empty() && bus.pcm_frames().size() == 2);
}
void mixer_fifo_at_sampling_edge() {
    Bus bus({0, 0, 0, 0});
    write(bus, 0x84, 0x80);
    write(bus, 0x82, 0x0304);
    write(bus, 0xa0, 0x04030201, 4);
    // Align timer start with a global PCM boundary. Every timer overflow
    // lands on a PCM frame; the new FIFO sample must be mixed first.
    bus.advance(511 - bus.cycles() % 512);
    start_timer(bus, 0, 65536 - 512);
    CHECK(bus.cycles() % 512 == 0);
    bus.set_pcm_capture(true);
    bus.advance(2048);
    CHECK(bus.pcm_frames().size() == 4);
    for (unsigned i = 0; i < 4; ++i)
        CHECK(bus.pcm_frames()[i] == (PcmFrame{int16_t((i + 1) * 128), int16_t((i + 1) * 128)}));
    bus.clear_pcm_frames();
    bus.advance(512 * (PcmFrame::capture_limit + 2));
    CHECK(bus.pcm_frames().size() == PcmFrame::capture_limit);
    CHECK(bus.dropped_pcm_frames() == 2);
    bus.clear_pcm_frames();
    CHECK(bus.dropped_pcm_frames() == 0 && bus.pcm_frames().empty());
}
// All native PWM instants contribute to the fixed-rate output, rather
// than ignoring the faster DAC modes selected by games.
void pwm_modes_and_bias() {
    for (unsigned mode = 1; mode < 4; ++mode) {
        Bus bus({0, 0, 0, 0});
        write(bus, 0x84, 0x80);
        write(bus, 0x82, 0x0304);
        write(bus, 0x88, 0x0200 | (mode << 14));
        // Eight original samples, all representable even at 6-bit PWM.
        write(bus, 0xa0, 0x20181008, 4);
        write(bus, 0xa0, 0x40383028, 4);
        bus.advance(511 - bus.cycles() % 512);
        start_timer(bus, 0, 65536 - (512 >> mode));
        bus.set_pcm_capture(true);
        Bus fine = bus;
        bus.advance(512);
        for (unsigned n = 0; n < 512; ++n)
            fine.advance(1);
        CHECK(pcm(bus) == pcm(fine));
        CHECK(bus.pcm_frames().size() == 1);
        int samples = 1 << mode;
        int16_t expected = int16_t(8 * (samples + 1) / 2 * 128);
        CHECK(bus.pcm_frames().front() == (PcmFrame{expected, expected}));
    }
    Bus transition({0, 0, 0, 0});
    write(transition, 0x84, 0x80);
    write(transition, 0x82, 0x0304);
    write(transition, 0x88, 0x4200);
    write(transition, 0xa0, 0x30282010, 4);
    transition.advance(511 - transition.cycles() % 512);
    start_timer(transition, 0, 65536 - 256);
    transition.set_pcm_capture(true);
    transition.advance(256);
    CHECK(transition.pcm_frames().empty());
    transition.clear_pcm_frames(); // draining must retain a partial window
    write(transition, 0x88, 0x0200);
    transition.advance(255);
    CHECK(transition.pcm_frames().size() == 1);
    CHECK(transition.pcm_frames().front() == (PcmFrame{3072, 3072}));
    Bus bus({0, 0, 0, 0});
    write(bus, 0x84, 0x80);
    write(bus, 0x82, 0x0304);
    write(bus, 0xa0, 0x7f7f7f7f, 4);
    write(bus, 0x88, 0x03fe); // almost at the top of the DAC range
    start_timer(bus, 0, 65536 - 64);
    bus.set_pcm_capture(true);
    bus.advance(512);
    CHECK(bus.pcm_frames().front() == PcmFrame{}); // positive excursion clipped
    write(bus, 0x88, 0xffff);
    CHECK(bus.peek(io_base + 0x88, 2) == 0xc3fe);
}
void playback_filter_rejects_dc_and_images() {
    PlaybackFilter filter;
    PcmFrame last;
    // Constant offset must decay while the other channel stays silent.
    for (int i = 0; i < 8192; ++i)
        last = filter.process({8192, 0});
    CHECK(std::abs(int(last.left)) <= 1 && last.right == 0);
    auto response = [&](double frequency) {
        filter.reset();
        double in_power = 0, out_power = 0;
        for (int n = 0; n < 8192; ++n) {
            auto sample = int16_t(12000 * std::sin(2 * std::numbers::pi * frequency * n /
                                                   PcmFrame::sample_rate));
            auto y = filter.process({sample, 0});
            CHECK(y.right == 0);
            if (n >= 1024) {
                in_power += double(sample) * sample;
                out_power += double(y.left) * y.left;
            }
        }
        return std::sqrt(out_power / in_power);
    };
    CHECK(response(1000) > 0.98 && response(1000) < 1.02);
    CHECK(response(14000) < 0.2);
    filter.reset();
    auto first = filter.process({-2000, 3000});
    for (int i=0;i<50;++i)
        filter.process({12000, -12000});
    filter.reset();
    CHECK(filter.process({-2000, 3000}) == first);
}
void source_filter_follows_timer_and_rejects_images() {
    Bus bus({0, 0, 0, 0});
    write(bus, 0x84, 0x80);
    write(bus, 0x82, 0x0304);
    start_timer(bus, 0, 65536 - 1596);
    CHECK(bus.direct_sound_rate() == 10512);
    write(bus, 0x82, 0x730c); // both routed, B uses timer 1
    start_timer(bus, 1, 65536 - 512);
    CHECK(bus.direct_sound_rate() == 32768);
    start_timer(bus, 1, 65536 - 2, 0x84); // B cascades timer 0
    write(bus, 0x82, 0x7008);
    CHECK(bus.direct_sound_rate() == 5256);
    write(bus, 0x84, 0);
    CHECK(bus.direct_sound_rate() == 0);

    SourceFilter filter;
    auto response = [&](unsigned rate, double frequency) {
        filter.reset();
        filter.set_source_rate(rate);
        double in_power = 0, out_power = 0;
        for (int i = 0; i < 8192; ++i) {
            auto sample = int16_t(10000 * std::sin(2 * std::numbers::pi * frequency * i /
                                                   PcmFrame::sample_rate));
            auto y = filter.process({sample, 0});
            CHECK(y.right == 0);
            if (i >= 1024) {
                in_power += double(sample) * sample;
                out_power += double(y.left) * y.left;
            }
        }
        return std::sqrt(out_power / in_power);
    };
    CHECK(response(10512, 4000) > 0.95);
    CHECK(response(10512, 6512) < 0.55);
    CHECK(response(10512, 10512) < 0.05);
    CHECK(response(32768, 6512) > 0.99); // do not suppress valid high-rate content.
    filter.reset();
    filter.set_source_rate(0);
    CHECK(filter.process({123, -456}) == (PcmFrame{123, -456}));
}
} // namespace

int main() {
    independent_timers_and_chunking();
    cascaded_timer_and_master();
    simultaneous_timer_order();
    dma_refill_threshold();
    bounded_capture_and_snapshot();
    mixer_routing_and_timing();
    mixer_fifo_at_sampling_edge();
    pwm_modes_and_bias();
    playback_filter_rejects_dc_and_images();
    source_filter_follows_timer_and_rejects_images();
    std::cout << "direct sound tests passed\n";
}
