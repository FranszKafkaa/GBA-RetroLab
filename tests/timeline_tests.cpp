#include "retrolab/timeline.hpp"
#include <iostream>
using namespace retro;
#define CHECK(x) do { if(!(x)) throw std::runtime_error(#x); } while(false)
void frame(Bus& b,Cpu& c,uint16_t keys) {
    auto n=b.video().frames();
    b.set_keys(keys);
    while(b.video().frames()==n)c.step();
}
int main(){
    Bus bus(video_demo());
    Cpu cpu(bus);
    bus.write(io_base+0x84,2,0x80,0,0);
    bus.write(io_base+0x82,2,0x0304,0,0);
    bus.write(io_base+0x100,4,0x0080f800,0,0);
    bus.write(io_base+0xa0,4,0x7f000180,0,0);
    Bus twin=bus;
    Cpu twin_cpu(twin);twin_cpu.state=cpu.state;
    bus.set_pcm_capture(true);bus.set_direct_sound_capture(true);bus.set_pixel_capture(true);
    frame(bus,cpu,1);frame(twin,twin_cpu,1);
    CHECK(machine_hash(bus,cpu.state)==machine_hash(twin,twin_cpu.state));
    CHECK(!bus.pcm_frames().empty()&&twin.pcm_frames().empty());
    auto original=machine_hash(bus,cpu.state);
    twin.patch_ram(ewram_base+2,2,3);
    CHECK(original!=machine_hash(twin,twin_cpu.state));
    Bus sram(std::vector<uint8_t>{'S','R','A','M','_','V',0,0});
    auto h=sram.state_hash();sram.write(0x0e000000,1,9,0,0);CHECK(h!=sram.state_hash());
    Bus rom(std::vector<uint8_t>(256));
    const uint8_t patch[]{0xaa};h=rom.state_hash();
    CHECK(rom.patch_rom(rom_base+0xc0,patch)&&h!=rom.state_hash());
    Bus before=bus;before.set_pcm_capture(!before.pcm_capture());
    CHECK(machine_hash(before,cpu.state)==original);
    Timeline timeline(35,5);
    std::vector<uint64_t> hashes(50);
    timeline.sync(bus,cpu.state);
    hashes[1]=original;
    for(unsigned i=2;i<45;++i){
        frame(bus,cpu,uint16_t(i&15));
        timeline.record(bus,cpu.state,uint16_t(i&15));
        hashes[i]=machine_hash(bus,cpu.state);
        bus.clear_pcm_frames();bus.clear_direct_sound_events();
    }
    CHECK(timeline.last()==44 && timeline.first()>1 && timeline.size()<=35);
    CHECK(!timeline.seek(1));
    auto restored=timeline.seek(31);
    CHECK(restored && machine_hash(*restored->bus,restored->cpu)==hashes[31]);
    CHECK(timeline.current()==31);
    auto forward=timeline.seek(44);
    CHECK(forward && machine_hash(*forward->bus,forward->cpu)==hashes[44]);
    restored=timeline.seek(31);
    bus=std::move(*restored->bus);cpu.state=restored->cpu;
    timeline.sync(bus,cpu.state);
    frame(bus,cpu,0x200);timeline.record(bus,cpu.state,0x200);
    CHECK(timeline.last()==32 && !timeline.seek(44));
    CHECK(machine_hash(bus,cpu.state)!=hashes[32]);
    bus.patch_ram(ewram_base+2,2,7);
    timeline.sync(bus,cpu.state);
    CHECK(timeline.size()==1 && timeline.first()==32);
    auto exact=timeline.seek(32);
    CHECK(exact && exact->bus->peek(ewram_base+2,2)==7);
    Bus watched({0x00,0x00,0x81,0xe5,0xfe,0xff,0xff,0xea});
    Cpu writer(watched);writer.state.r[0]=0x11223344;writer.state.r[1]=ewram_base;
    Timeline changes;
    changes.sync(watched,writer.state);frame(watched,writer,0);changes.record(watched,writer.state,0);
    auto before_watch=machine_hash(watched,writer.state);
    auto report=changes.inspect(ewram_base,4,1);
    CHECK(report && report->before==0 && report->after==0x11223344 && report->changes==1);
    CHECK(report->writer_pc==rom_base && report->dma_channel<0 && report->cycle>0);
    CHECK(changes.current()==1 && machine_hash(watched,writer.state)==before_watch);
    CHECK(!changes.inspect(io_base,4,1) && !changes.inspect(ewram_base,4,0));
    std::cout<<"timeline tests passed\n";
}
