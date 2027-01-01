#include "retrolab/core.hpp"
#include <algorithm>
#include <iostream>
using namespace retro;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::to_string(__LINE__)+": " #x);}while(false)
void w(Bus& b,unsigned offset,uint16_t value){b.write(io_base+offset,2,value,0,0);}
void square_and_routing(){
    Bus b({0,0,0,0});w(b,0x84,0x80);w(b,0x80,0x1177);w(b,0x82,2);
    w(b,0x62,0xf080);w(b,0x64,0x8400);
    CHECK((b.peek(io_base+0x84,2)&1)==1);
    b.set_pcm_capture(true);Bus fine=b;
    b.advance(131072);for(unsigned i=0;i<131072;i+=64)fine.advance(64);
    CHECK(std::ranges::equal(b.pcm_frames(),fine.pcm_frames()));
    bool pos=false,zero=false;
    for(auto v:b.pcm_frames()){CHECK(v.left==v.right && (v.left==0||v.left==7680));pos|=v.left>0;zero|=v.left==0;}
    CHECK(pos&&zero);
    b.clear_pcm_frames();w(b,0x80,0x1070);b.advance(32768);
    bool audible=false;for(auto v:b.pcm_frames()){CHECK(v.right==0);audible|=v.left!=0;}
    CHECK(audible);
    w(b,0x84,0);CHECK(b.peek(io_base+0x84,2)==0);b.clear_pcm_frames();b.advance(2048);
    for(auto v:b.pcm_frames())CHECK(v==PcmFrame{});
}
void length_envelope_sweep(){
    Bus b({0,0,0,0});w(b,0x84,0x80);w(b,0x80,0x2277);w(b,0x82,2);
    w(b,0x68,0xf0bf);w(b,0x6c,0xc400);
    CHECK((b.peek(io_base+0x84,2)&2)!=0);b.advance(131072);
    CHECK((b.peek(io_base+0x84,2)&2)==0);
    w(b,0x68,0x2180);w(b,0x6c,0x8400);
    b.set_pcm_capture(true);b.advance(300000);
    bool audible=false;for(auto v:b.pcm_frames())audible|=v.left!=0;
    CHECK(audible);
    b.advance(400000);b.clear_pcm_frames();b.advance(16384);
    for(auto v:b.pcm_frames())CHECK(v==PcmFrame{});
    CHECK((b.peek(io_base+0x84,2)&2)!=0);
    w(b,0x60,0x11);w(b,0x62,0xf080);w(b,0x64,0x8000|1900);
    CHECK((b.peek(io_base+0x84,2)&1)==0);
}
void wave_and_noise(){
    Bus b({0,0,0,0});w(b,0x84,0x80);w(b,0x82,2);
    w(b,0x70,0x40);
    for(unsigned offset=0x90;offset<0xa0;offset+=2)w(b,offset,offset<0x98?0xffff:0);
    w(b,0x70,0);CHECK(b.peek(io_base+0x90,2)==0);
    w(b,0x90,0x1234);w(b,0x70,0x40);CHECK(b.peek(io_base+0x90,2)==0xffff);
    w(b,0x70,0x80);w(b,0x72,0x2000);w(b,0x74,0x8400);
    w(b,0x80,0x4477);b.set_pcm_capture(true);b.advance(262144);
    bool pos=false,zero=false;for(auto v:b.pcm_frames()){pos|=v.left>0;zero|=v.left==0;}
    CHECK(pos&&zero&&(b.peek(io_base+0x84,2)&4));
    b.clear_pcm_frames();w(b,0x70,0);w(b,0x80,0x8877);
    w(b,0x78,0xf000);w(b,0x7c,0x8043);
    // Align capture boundaries for comparison.
    b.advance(512-b.cycles()%512);b.clear_pcm_frames();
    Bus clone=b;clone.set_pcm_capture(false);clone.advance(32768);clone.set_pcm_capture(true);
    b.advance(32768);b.clear_pcm_frames();
    b.advance(65536);clone.advance(65536);
    CHECK(std::ranges::equal(b.pcm_frames(),clone.pcm_frames()));
    pos=zero=false;for(auto v:b.pcm_frames()){pos|=v.left>0;zero|=v.left==0;}
    CHECK(pos&&zero&&(b.peek(io_base+0x84,2)&8));
}
void mixed_fifo_and_psg(){
    Bus b({0,0,0,0});
    w(b,0x84,0x80);w(b,0x80,0x1077);w(b,0x82,0x0306);
    w(b,0x62,0xf080);w(b,0x64,0x8000); // slow square starts high
    b.write(io_base+0xa0,4,0x10101010,0,0);
    b.write(io_base+0xa0,4,0x10101010,0,0);
    b.advance(511-b.cycles()%512);
    b.write(io_base+0x100,4,0x0080fe00,0,0);
    b.set_pcm_capture(true);b.advance(2048);
    CHECK(b.pcm_frames().size()==4);
    for(auto f:b.pcm_frames())CHECK(f.left==9728&&f.right==2048);
}
void two_wave_banks(){
    Bus b({0,0,0,0});w(b,0x84,0x80);
    w(b,0x70,0x40);for(unsigned offset=0x90;offset<0xa0;offset+=2)w(b,offset,0xffff);
    w(b,0x70,0);for(unsigned offset=0x90;offset<0xa0;offset+=2)w(b,offset,0);
    w(b,0x70,0xa0);w(b,0x72,0x2000);w(b,0x74,0x87ff);
    CHECK((b.peek(io_base+0x70,2)&64)==0&&b.peek(io_base+0x90,2)==0);
    b.advance(260);
    CHECK((b.peek(io_base+0x70,2)&64)!=0&&b.peek(io_base+0x90,2)==0xffff);
}
int main(){try{square_and_routing();length_envelope_sweep();wave_and_noise();mixed_fifo_and_psg();two_wave_banks();std::cout<<"PSG tests passed\n";}
catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
