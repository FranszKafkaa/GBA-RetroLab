#include "retrolab/mod.hpp"
#include <algorithm>
#include <array>
#include <iostream>
#include <stdexcept>
#include <string_view>
using namespace retro;
#define CHECK(x) do { if(!(x)) throw std::runtime_error(#x); } while(false)
using Bytes=std::vector<uint8_t>;
template<class F> void rejects(F f) {bool fail=false;try{f();}catch(const std::exception&){fail=true;}CHECK(fail);}
int main() {
    Bytes base{0,1,2,3,4,5,6,7,8,9};
    auto changed=base;changed[2]=99;changed[3]=100;changed[8]=88;
    for(auto format:{PatchFormat::ips,PatchFormat::bps}) {
        auto p=create_patch(base,changed,format);
        CHECK(detect_patch(p)==format);
        CHECK(apply_patch(base,p)==changed);
        CHECK(apply_patch(base,create_patch(base,base,format))==base);
    }
    Bytes expected_ips{'P','A','T','C','H',0,0,2,0,2,99,100,0,0,8,0,1,88,'E','O','F'};
    CHECK(create_patch(base,changed,PatchFormat::ips)==expected_ips);
    Bytes rle{'P','A','T','C','H',0,0,2,0,0,0,3,42,'E','O','F'};
    auto rle_target=base;std::fill(rle_target.begin()+2,rle_target.begin()+5,42);
    CHECK(apply_patch(base,rle)==rle_target);
    auto exhausted=expected_ips;exhausted.pop_back();rejects([&]{apply_patch(base,exhausted);});
    auto out=expected_ips;out[7]=10;rejects([&]{apply_patch(base,out);});
    auto wrong=rle;wrong[10]=0;wrong[11]=0;rejects([&]{apply_patch(base,wrong);});
    Bytes large(0x1000001),large_target=large;
    large_target[0x454f46]=123;
    auto eof=create_patch(large,large_target,PatchFormat::ips);
    CHECK(apply_patch(large,eof)==large_target);
    large_target.back()=45;
    rejects([&]{create_patch(large,large_target,PatchFormat::ips);});
    CHECK(apply_patch(large,create_patch(large,large_target,PatchFormat::bps))==large_target);
    auto bps=create_patch(base,changed,PatchFormat::bps);
    auto bad_base=base;bad_base[0]=99;rejects([&]{apply_patch(bad_base,bps);});
    bps.back()^=1;rejects([&]{apply_patch(base,bps);});
    rejects([&]{create_patch(base,Bytes{1},PatchFormat::bps);});
    // The fixture is independently assembled from the BPS wire format and CRCs.
    const Bytes fixture={66,80,83,49,138,138,128,132,134,136,143,132,130,139,129,77,207,117,204,101,99,69,92,209,81,56,224,170};
    Bytes multi_source(300,17),multi_target=multi_source;
    multi_target[260]=34;
    const Bytes multi_expected={66,80,83,49,44,129,44,129,128,12,135,129,34,24,128,98,242,213,198,169,64,49,42,185,21,26,186};
    CHECK(create_patch(multi_source,multi_target,PatchFormat::bps)==multi_expected);
    CHECK(apply_patch(multi_source,multi_expected)==multi_target);
    Bytes ips_long(70000,0),ips_long_target(70000,1);
    CHECK(apply_patch(ips_long,create_patch(ips_long,ips_long_target,PatchFormat::ips))==ips_long_target);
    const Bytes fixture_base{10,20,30,40,50,60,70,80,90,100};
    const Bytes fixture_target{10,20,50,60,50,60,50,60,20,77};
    CHECK(apply_patch(fixture_base,fixture)==fixture_target);
    const std::vector<Bytes> malformed{
        {66,80,83,49,138,138,128,131,128,207,117,204,101,207,117,204,101,154,113,31,33},
        {66,80,83,49,138,138,128,130,131,207,117,204,101,207,117,204,101,97,38,80,247},
        {66,80,83,49,138,138,255,207,117,204,101,207,117,204,101,65,14,226,136},
        {66,80,83,49,0,0,0,0,0,0,0,0,0,0,0,128,207,117,204,101,207,117,204,101,94,198,81,43},
        {66,80,83,49,138,138,128,252,207,117,204,101,207,117,204,101,156,160,173,207},
        {66,80,83,49,138,138,128,129,207,117,204,101,207,117,204,101,30,132,65,206}
    };
    for(const auto& invalid:malformed)rejects([&]{apply_patch(fixture_base,invalid);});
    ModSession mod(base,3);
    const std::array<uint8_t,2> replacement{99,100};
    CHECK(mod.edit(2,replacement));
    CHECK(mod.changed_bytes()==2 && mod.original()[2]==2 && mod.image()[2]==99);
    CHECK(mod.undo() && mod.changed_bytes()==0 && mod.redo() && mod.image()[3]==100);
    CHECK(mod.undo() && mod.edit(8,std::array<uint8_t,1>{88}) && !mod.redo());
    auto before=Bytes(mod.image().begin(),mod.image().end());
    rejects([&]{mod.import_patch(bps);});
    CHECK(std::equal(before.begin(),before.end(),mod.image().begin()));
    CHECK(mod.import_patch(create_patch(before,changed,PatchFormat::bps)));
    CHECK(mod.changed_bytes()==3);
    CHECK(mod.undo() && std::equal(before.begin(),before.end(),mod.image().begin()));
    CHECK(mod.redo());
    CHECK(apply_patch(base,mod.export_patch(PatchFormat::bps))==changed);
    CHECK(mod.reset() && mod.changed_bytes()==0 && mod.undo() && mod.changed_bytes()==3);
    rejects([&]{mod.edit(10,replacement);});
    CHECK(mod.original()[2]==2 && mod.image()[2]==99);
    ModSession graphics(Bytes(128));
    std::array<uint8_t,64> tile{};
    for(unsigned i=0;i<tile.size();++i)tile[i]=uint8_t(i%16);
    CHECK(graphics.edit_tile(0,4,tile));
    CHECK(graphics.image()[0]==0x10 && graphics.image()[1]==0x32 && graphics.tile(0,4)==tile);
    CHECK(graphics.edit_color(64,3,{31,0,17}));
    CHECK(graphics.image()[70]==31 && graphics.image()[71]==68);
    CHECK((graphics.color(64,3)==std::array<uint8_t,3>{31,0,17}));
    CHECK(graphics.undo() && graphics.image()[70]==0 && graphics.redo());
    for(unsigned i=0;i<tile.size();++i)tile[i]=uint8_t(i+128);
    CHECK(graphics.edit_tile(0,8,tile) && graphics.tile(0,8)==tile);
    rejects([&]{graphics.edit_tile(0,4,tile);});
    rejects([&]{graphics.edit_tile(120,8,tile);});
    rejects([&]{graphics.edit_color(64,3,{32,0,0});});
    rejects([&]{graphics.edit_color(128,0,{1,1,1});});
    CHECK(graphics.tile(0,8)==tile && graphics.original()[0]==0);
    ModSession bounded(Bytes(8),2);
    for(unsigned i=0;i<3;++i)CHECK(bounded.edit(i,std::array<uint8_t,1>{1}));
    CHECK(bounded.undo() && bounded.undo() && !bounded.undo() && bounded.image()[0]==1);
    std::cout<<"RetroMod tests passed\n";
}
