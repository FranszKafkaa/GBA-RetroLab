#include "retrolab/audio_explorer.hpp"
#include <stdexcept>
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)
#include <iostream>
using namespace retro;
int main() {
    AudioClip clip(4);
    const PcmFrame first[]{{1,-2},{3,-4},{5,-6}};
    const PcmFrame second[]{{7,-8},{9,-10}};
    clip.append(first);
    clip.append(second);
    auto samples=clip.samples();
    CHECK(samples.size()==4 && samples.front()==first[1] && samples.back()==second[1]);
    auto bytes=clip.wav();
    auto u32=[&](unsigned p){return uint32_t(bytes[p])|uint32_t(bytes[p+1])<<8|uint32_t(bytes[p+2])<<16|uint32_t(bytes[p+3])<<24;};
    CHECK(bytes.size()==60 && u32(4)==52 && u32(24)==32768 && u32(40)==16);
    CHECK(bytes[44]==3 && bytes[45]==0 && bytes[46]==252 && bytes[47]==255);
    DirectSoundEvent e{};e.cycle=512;e.channel=1;e.timer=1;e.sample=-8;e.fifo_level=7;e.underflow=true;
    clip.observe({&e,1});
    e.cycle=1536;e.underflow=false;clip.observe({&e,1});
    CHECK(clip.channels()[1].rate==16384 && clip.channels()[1].underflows==1);
    clip.discontinuity();
    CHECK(clip.samples().empty() && clip.channels()[1].events==0 && clip.wav().size()==44);
    std::cout<<"audio explorer tests passed\n";
}
