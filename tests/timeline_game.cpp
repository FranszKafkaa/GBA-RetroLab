// Optional local-ROM integration. No commercial ROM, image or audio is
// bundled, exported, or required by CTest.
#include "retrolab/debug.hpp"
#include "retrolab/timeline.hpp"
#include <chrono>
#include <fstream>
#include <iostream>

using namespace retro;
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    std::ifstream file(argv[1],std::ios::binary);
    if(!file)return 2;
    Bus bus(std::vector<uint8_t>((std::istreambuf_iterator<char>(file)),{}));
    Coverage coverage(bus.rom_size());bus.set_trace(&coverage);
    Cpu cpu(bus);Timeline timeline;
    const auto start=std::chrono::steady_clock::now();
    for(unsigned i=0;i<660;++i) {
        timeline.sync(bus,cpu.state);
        auto frame=bus.video().frames();
        uint16_t keys=i==150||i==250?8:0;
        bus.set_keys(keys);
        for(unsigned steps=0;bus.video().frames()==frame;++steps) {
            if(steps==2000000)throw std::runtime_error("frame stalled");
            cpu.step();
        }
        timeline.record(bus,cpu.state,keys);
    }
    const auto end=std::chrono::steady_clock::now();
    for(auto frame : {timeline.last()-143,timeline.last()-61,timeline.last()-13,timeline.last()}) {
        auto restored=timeline.seek(frame);
        if(!restored||machine_hash(*restored->bus,restored->cpu)!=timeline.current_hash())
            throw std::runtime_error("local replay failed: "+timeline.status());
        std::cout<<"verified frame "<<frame<<" hash "<<std::hex<<restored->hash<<std::dec<<"\n";
    }
    auto report=timeline.inspect(ewram_base,4,timeline.last());
    if(!report)throw std::runtime_error("local memory replay failed: "+timeline.status());
    std::cout<<"history "<<timeline.first()<<".."<<timeline.last()
             <<"; "<<timeline.size()<<" frames; memory replay verified; "
             <<std::chrono::duration<double>(end-start).count()<<" s\n";
}
