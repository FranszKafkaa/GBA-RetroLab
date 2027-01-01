#include "retrolab/psg.hpp"
#include <algorithm>

namespace retro {
namespace {
constexpr unsigned length_register[]{0x62,0x68,0x72,0x78};
constexpr unsigned control_register[]{0x64,0x6c,0x74,0x7c};
constexpr unsigned length_max[]{64,64,256,64};
constexpr unsigned duty_patterns[]{0x01,0x81,0x87,0x7e};
constexpr uint64_t sequencer_interval=32768; // CPU clock / 512 Hz
uint16_t readable_mask(unsigned offset) {
    switch(offset) {
    case 0x60:return 0x007f;
    case 0x62:case 0x68:return 0xffc0;
    case 0x64:case 0x6c:case 0x74:return 0x4000;
    case 0x70:return 0x00e0;
    case 0x72:return 0xe000;
    case 0x78:return 0xff00;
    case 0x7c:return 0x40ff;
    case 0x80:return 0xff77;
    default:return 0;
    }
}
uint16_t writable_mask(unsigned offset) {
    if(offset==0x62||offset==0x68)return 0xffff;
    if(offset==0x64||offset==0x6c||offset==0x74)return 0xc7ff;
    if(offset==0x72)return 0xe0ff;
    if(offset==0x78)return 0xff3f;
    if(offset==0x7c)return 0xc0ff;
    return readable_mask(offset);
}
}
void Psg::master(bool enabled,uint64_t cycle) {
    advance(cycle);
    if(enabled==powered_)return;
    powered_=enabled;
    sequence_step_=0;
    sequence_edge_=cycle+sequencer_interval;
    if(!enabled) {
        regs_.fill(0);
        channels_={};
        sweep_enabled_=sweep_negated_=false;
        sweep_shadow_=sweep_counter_=0;
    }
}
unsigned Psg::period(unsigned i) const {
    if(i<2)return 16*(2048-channels_[i].frequency);
    if(i==2)return 8*(2048-channels_[i].frequency);
    unsigned noise=reg(0x7c);
    unsigned divisor=noise&7;
    return (divisor?64*divisor:32)<<(noise>>4&15);
}
unsigned Psg::playback_bank() const {
    unsigned selected=(reg(0x70)>>6)&1;
    if(channels_[2].enabled&&(reg(0x70)&32))selected^=channels_[2].phase>>5;
    return selected;
}
unsigned Psg::flags() const {
    unsigned status=0;
    for(unsigned i=0;i<4;++i)if(channels_[i].enabled)status|=1u<<i;
    return status;
}
void Psg::oscillators(uint64_t cycle) {
    for(unsigned i=0;i<4;++i) {
        auto& ch=channels_[i];
        if(!ch.enabled||ch.edge>cycle)continue;
        unsigned step=period(i);
        uint64_t count=(cycle-ch.edge)/step+1;
        ch.edge+=count*step;
        if(i<2)ch.phase=(ch.phase+count)&7;
        else if(i==2)ch.phase=(ch.phase+count)&((reg(0x70)&32)?63:31);
        else {
            bool narrow=reg(0x7c)&8;
            // The 15-bit LFSR may be stepped many times during muted replay.
            // Its periodic sequence repeats after 32767 or 127 transitions.
            if(count>32767&&!narrow&&ch.lfsr)count%=32767;
            while(count--) {
                unsigned feedback=(ch.lfsr^(ch.lfsr>>1))&1;
                ch.lfsr=uint16_t((ch.lfsr>>1)|(feedback<<14));
                if(narrow)ch.lfsr=uint16_t((ch.lfsr&~0x40u)|(feedback<<6));
            }
        }
    }
}
int Psg::swept_frequency() {
    unsigned shift=reg(0x60)&7;
    int delta=int(sweep_shadow_>>shift);
    if(reg(0x60)&8){delta=-delta;sweep_negated_=true;}
    return int(sweep_shadow_)+delta;
}
void Psg::sequencer() {
    if(!(sequence_step_&1)) {
        for(unsigned i=0;i<4;++i) {
            auto& ch=channels_[i];
            if((reg(control_register[i])&0x4000)&&ch.length&&!--ch.length)ch.enabled=false;
        }
    }
    if(sequence_step_==2||sequence_step_==6) {
        if(sweep_counter_&&!--sweep_counter_) {
            unsigned pace=(reg(0x60)>>4)&7;
            sweep_counter_=pace?pace:8;
            if(sweep_enabled_&&pace&&channels_[0].enabled&&(reg(0x60)&7)) {
                int next=swept_frequency();
                if(next<0||next>2047)channels_[0].enabled=false;
                else {
                    sweep_shadow_=channels_[0].frequency=unsigned(next);
                    reg(0x64)=(reg(0x64)&0x4000)|unsigned(next);
                    if(swept_frequency()>2047)channels_[0].enabled=false;
                }
            }
        }
    }
    if(sequence_step_==7) {
        for(unsigned i:{0u,1u,3u}) {
            auto& ch=channels_[i];
            unsigned envelope=reg(length_register[i])>>8,pace=envelope&7;
            if(!ch.enabled||!pace)continue;
            if(ch.envelope_counter&&!--ch.envelope_counter) {
                ch.envelope_counter=pace;
                if(envelope&8){if(ch.volume<15)++ch.volume;}
                else if(ch.volume) --ch.volume;
            }
        }
    }
    sequence_step_=(sequence_step_+1)&7;
}
void Psg::advance(uint64_t cycle) {
    if(cycle<time_)return;
    if(powered_) {
        while(sequence_edge_<=cycle) {
            oscillators(sequence_edge_);
            sequencer();
            sequence_edge_+=sequencer_interval;
        }
        oscillators(cycle);
    }
    time_=cycle;
}
void Psg::trigger(unsigned i) {
    auto& ch=channels_[i];
    if(!ch.length) {
        ch.length=length_max[i];
        if((reg(control_register[i])&0x4000)&&(sequence_step_&1))--ch.length;
    }
    if(i==2)ch.enabled=bool(reg(0x70)&0x80);
    else {
        unsigned envelope=reg(length_register[i])>>8;
        ch.enabled=bool(envelope&0xf8);
        ch.volume=envelope>>4;
        ch.envelope_counter=(envelope&7)?envelope&7:8;
    }
    ch.frequency=reg(control_register[i])&2047;
    ch.edge=time_+period(i);
    if(i==2)ch.phase=0;
    if(i==3)ch.lfsr=0x7fff;
    if(i==0) {
        unsigned sweep=reg(0x60);
        sweep_shadow_=ch.frequency;
        sweep_counter_=(sweep>>4)&7;
        sweep_enabled_=sweep_counter_||(sweep&7);
        if(!sweep_counter_)sweep_counter_=8;
        sweep_negated_=false;
        if((sweep&7)&&swept_frequency()>2047)ch.enabled=false;
    }
}
void Psg::write(unsigned offset,uint16_t value,uint16_t mask,uint64_t cycle) {
    advance(cycle);
    auto merge=[&](uint16_t old){return uint16_t((old&~mask)|(value&mask));};
    if(offset>=0x90&&offset<0xa0) {
        auto& bank=wave_[playback_bank()^1u];
        unsigned n=offset-0x90;
        auto joined=merge(uint16_t(bank[n]|(bank[n+1]<<8)));
        bank[n]=uint8_t(joined);bank[n+1]=uint8_t(joined>>8);
        return;
    }
    if(!powered_||offset<0x60||offset>0x80||!writable_mask(offset))return;
    auto previous=reg(offset);
    reg(offset)=merge(previous)&writable_mask(offset);
    if(offset==0x60&&sweep_negated_&&(previous&8)&&!(reg(offset)&8))channels_[0].enabled=false;
    if(offset==0x70&&!(reg(offset)&0x80))channels_[2].enabled=false;
    for(unsigned i=0;i<4;++i) {
        auto& ch=channels_[i];
        if(offset==length_register[i]) {
            unsigned m=i==2?255:63;
            if(mask&m)ch.length=length_max[i]-(reg(offset)&m);
            if(i!=2&&!(reg(offset)&0xf800))ch.enabled=false;
        }
        if(offset==control_register[i]) {
            const bool retrigger=(value&mask&0x8000)!=0;
            if(i<3)ch.frequency=reg(offset)&2047;
            if(!(previous&0x4000)&&(reg(offset)&0x4000)&&(sequence_step_&1)&&ch.length) {
                if(!--ch.length&&!retrigger)ch.enabled=false;
            }
            reg(offset)&=~0x8000u; // trigger is a command, not a retained bit
            if(retrigger)trigger(i);
        }
    }
}
uint16_t Psg::read(unsigned offset,uint64_t cycle) const {
    if(offset>=0x90&&offset<0xa0) {
        Psg copy=*this;copy.advance(cycle);
        const auto& bank=copy.wave_[copy.playback_bank()^1u];
        unsigned n=offset-0x90;
        return uint16_t(bank[n]|(bank[n+1]<<8));
    }
    if(offset<0x60||offset>0x80)return 0;
    if(offset==0x70&&(reg(offset)&32)&&channels_[2].enabled) {
        Psg copy=*this;copy.advance(cycle);
        return uint16_t((reg(offset)&~64u)|(copy.playback_bank()<<6));
    }
    return reg(offset)&readable_mask(offset);
}
unsigned Psg::active_mask(uint64_t cycle) const {
    if(!powered_||!flags())return 0;
    Psg copy=*this;copy.advance(cycle);return copy.flags();
}
bool Psg::audible(uint64_t cycle) const {
    unsigned routes=(reg(0x80)>>8)|(reg(0x80)>>12);
    if(!powered_||!(flags()&routes&15))return false;
    Psg copy=*this;copy.advance(cycle);
    for(unsigned i=0;i<4;++i)if(copy.channels_[i].enabled&&(routes&(1u<<i))) {
        if(i==2 ? bool(copy.reg(0x72)&0xe000) : copy.channels_[i].volume!=0)return true;
    }
    return false;
}
int Psg::sample(unsigned i) const {
    const auto& ch=channels_[i];
    if(!ch.enabled)return 0;
    if(i<2) {
        unsigned duty=(reg(length_register[i])>>6)&3;
        return duty_patterns[duty]&(1u<<ch.phase)?int(ch.volume):0;
    }
    if(i==3)return ch.lfsr&1?int(ch.volume):0;
    unsigned byte=wave_[playback_bank()][(ch.phase&31)/2];
    int value=int((byte>>((ch.phase&1)?0:4))&15);
    unsigned volume=reg(0x72);
    if(volume&0x8000)return value*3/4;
    switch((volume>>13)&3) {
    case 1:return value;
    case 2:return value/2;
    case 3:return value/4;
    default:return 0;
    }
}
std::array<int,2> Psg::mix(uint64_t cycle,unsigned ratio) {
    advance(cycle);
    std::array<int,2> result{};
    if(!powered_)return result;
    auto stereo=reg(0x80);
    for(unsigned i=0;i<4;++i) {
        int v=sample(i);
        if(stereo&(1u<<(12+i)))result[0]+=v*(1+((stereo>>4)&7));
        if(stereo&(1u<<(8+i)))result[1]+=v*(1+(stereo&7));
    }
    unsigned divisor=ratio==0?4:ratio==1?2:1;
    result[0]/=int(divisor);result[1]/=int(divisor);
    return result;
}
} // namespace retro
