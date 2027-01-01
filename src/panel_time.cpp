#include "internal/panel_paint.hpp"
#include <algorithm>

namespace retro {
using namespace panel_paint;
namespace {
constexpr int start_x=548,bar_y=158,bar_width=528;
std::string hash_text(uint64_t h){return addr(unsigned(h>>32))+addr(unsigned(h));}
}
void Panel::click_time(int x,int y,const Timeline& history) {
    x-=extra;
    if(history.empty())return;
    if(x>=start_x&&x<start_x+bar_width&&y>=bar_y-12&&y<bar_y+58) {
        auto range=history.last()-history.first();
        timeRequest=history.first()+(uint64_t(x-start_x)*range+(bar_width-1)/2)/(bar_width-1);
    }
    if(x>=start_x&&x<start_x+bar_width&&y>=240&&y<274) {
        auto current=history.current();
        unsigned button=(x-start_x)/132;
        if(button==0)timeRequest=history.first();
        if(button==1)timeRequest=current>history.first()?current-1:current;
        if(button==2)timeRequest=current<history.last()?current+1:current;
        if(button==3)timeRequest=history.last();
    }
}
void Panel::draw_time(SDL_Renderer* r,const Timeline& history) {
    box(r,528,48,568,647,surface);
    label(r,548,66,teal,"TIME TRAVEL DEBUGGER / VERIFIED REPLAY");
    label(r,548,88,muted,"Checkpoints every 15 frames; bounded history (~10s).");
    if(history.empty()) {
        label(r,548,123,amber,"No history yet. Run or step a frame.");return;
    }
    auto range=std::max<uint64_t>(1,history.last()-history.first());
    auto position=[&](uint64_t frame){return start_x+int((frame-history.first())*(bar_width-1)/range);};
    label(r,548,122,ink,"FRAME "+num(history.current())+" / "+num(history.last()));
    box(r,start_x,bar_y,bar_width,32,empty);
    for(const auto& frame:history.frames())
        if(frame.checkpoint)box(r,position(frame.frame),bar_y,2,32,blue);
    int x=position(history.current());
    box(r,x,bar_y-6,3,44,teal);
    label(r,548,202,muted,num(history.first()));
    label(r,1006,202,muted,num(history.last()));
    for(int n=0;n<4;++n) {
        box(r,548+n*132,240,128,34,active);
        label(r,558+n*132,253,teal,std::array{"HOME FIRST","[ BACK","] FORWARD","END LATEST"}[n]);
    }
    label(r,548,295,ink,"STATE HASH  "+hash_text(history.current_hash()));
    label(r,548,317,muted,num(history.size())+" recorded states   BLUE = checkpoints");
    label(r,548,347,amber,timeLiveMatches?history.status().substr(0,66):"Live state between frames; click history to restore.");
    if(history.current()<history.last()) {
        label(r,548,375,teal,"Recorded future available. Space or N creates a branch.");
    }
    label(r,548,414,teal,"MEMORY CHANGE / PREVIOUS FRAME");
    label(r,548,435,ink,history.empty()?"":(timeEditing?"ADDRESS "+timeInput+"_":"G ADDRESS "+addr(timeAddress)+"   V WIDTH "+num(timeWidth)+"   M INSPECT"));
    if(timeWatch && timeWatch->frame==history.current()) {
        const auto& w=*timeWatch;
        label(r,548,459,ink,"BEFORE "+addr(w.before)+"   AFTER "+addr(w.after));
        label(r,548,482,muted,num(w.writes)+" writes / "+num(w.changes)+" value changes");
        if(w.changes) {
            label(r,548,505,teal,"LAST CHANGER "+addr(w.writer_pc)+(w.dma_channel<0?" CPU":" DMA "+num(w.dma_channel)));
            label(r,548,528,muted,"CYCLE "+num(w.cycle));
        }
    }
    label(r,548,551,amber,timeWatchStatus.substr(0,66));
    label(r,548,584,muted,"Replays recorded keys; checks all hardware-state hashes.");
    label(r,548,606,muted,"Host audio and observation reset on seek.");
    label(r,548,628,muted,"Continuing from an unrecorded state starts new history.");
    label(r,548,654,ink,"[ ] FRAME   , . 30 FRAMES   SPACE BRANCH/RUN");
}
} // namespace retro
