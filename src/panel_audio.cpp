#include "internal/panel_paint.hpp"
#include <algorithm>

namespace retro {
using namespace panel_paint;
void Panel::draw_audio(SDL_Renderer* r,const Bus& bus) {
    box(r,528,48,568,647,surface);
    label(r,548,66,teal,"AUDIO EXPLORER / LIVE MIX CAPTURE");
    label(r,548,87,muted,"32,768 Hz / stereo / signed PCM / last 4 seconds");
    const auto samples=audioClip.samples();
    label(r,548,110,ink,num(samples.size())+" frames   "+num(samples.size()*1000/PcmFrame::sample_rate)+" ms");
    for(int channel=0;channel<2;++channel) {
        const int y=135+channel*112, mid=y+48;
        box(r,548,y,528,96,0x0c1421);
        label(r,554,y+7,muted,channel?"R":"L");
        box(r,548,mid,528,1,empty);
        for(unsigned x=0;x<528&&!samples.empty();++x) {
            const auto start=x*samples.size()/528;
            const auto end=std::min(samples.size(),std::max(start+1,(x+1)*samples.size()/528));
            if(start>=end) continue;
            int lo=32767,hi=-32768;
            for(auto n=start;n<end;++n) {
                int value=channel?samples[n].right:samples[n].left;
                lo=std::min(lo,value);hi=std::max(hi,value);
            }
            int a=mid-hi*46/32768,b=mid-lo*46/32768;
            box(r,548+x,a,1,std::max(1,b-a+1),channel?blue:teal);
        }
    }
    auto control=bus.peek(io_base+0x82,2);
    label(r,548,364,teal,"DIRECT SOUND / OBSERVED TIMER EVENTS");
    for(unsigned n=0;n<2;++n) {
        auto ch=audioClip.channels()[n];
        const int y=386+60*n;
        label(r,548,y,ink,std::string(n?"FIFO B":"FIFO A")+"   timer "+num(ch.timer)+"   "+num(ch.rate)+" Hz");
        label(r,548,y+19,muted,"last "+std::to_string(ch.sample)+"   FIFO "+num(bus.fifo_level(n))+"/32   underflows "+num(ch.underflows));
        label(r,548,y+38,muted,std::string(control&(1u<<(9+4*n))?"L ":"- ")+(control&(1u<<(8+4*n))?"R":"-")+"   "+num(ch.events)+" events");
    }
    label(r,548,516,teal,"PSG / HARDWARE STATUS");
    auto flags=bus.peek(io_base+0x84,2);
    for(unsigned n=0;n<4;++n) {
        box(r,548+132*n,538,124,30,flags&(1u<<n)?active:empty);
        label(r,557+132*n,549,flags&(1u<<n)?teal:muted,std::array{"1 SWEEP","2 PULSE","3 WAVE","4 NOISE"}[n]);
    }
    label(r,548,587,muted,"Mixed capture; individual ROM sample format not inferred.");
    label(r,548,611,ink,"SPACE RUN/PAUSE    P PLAY/STOP    J LOOP    V WAV    C CLEAR");
    label(r,548,639,amber,audioStatus.substr(0,66));
}
} // namespace retro
