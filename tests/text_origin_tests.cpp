#include "retrolab/text_origin.hpp"
#include <iostream>
#include <algorithm>
using namespace retro;
#define CHECK(x) do{if(!(x))throw std::runtime_error("Failed: " #x);}while(false)
int main(){
 // Write an original ASCII word to RAM, read its first byte and render
 // its value into a real Mode 3 pixel. No game assets or mocked CPU.
 std::vector<uint8_t> rom(0xe0);
 const uint32_t insns[]={0xe59f0014,0xe59f1014,0xe5801000,0xe5d02000,0xe59f300c,0xe1c320b0,0xeafffffe,
                         ewram_base,0x44434241,vram_base};
 for(unsigned n=0;n<std::size(insns);++n)for(unsigned j=0;j<4;++j)rom[n*4+j]=uint8_t(insns[n]>>(8*j));
 // Unrelated printable occurrence and a wide string in cartridge data.
 for(unsigned n=0;n<4;++n)rom[0xc0+n]="ABCD"[n];
 for(unsigned n=0;n<4;++n)rom[0xc8+2*n]="ABCD"[n];
 Bus bus(rom); Cpu cpu(bus);
 bus.write(io_base+0x20,2,256,0,0);bus.write(io_base+0x26,2,256,0,0);
 bus.write(io_base,2,0x403,0,0);
 TextHistory history;
 history.remember(bus,cpu.state,0);
 bus.set_keys(0);
 while(bus.video().frames()==0)cpu.step();
 CHECK(bus.video().frame()[0]==0x41);
 auto candidates=find_text_sources(bus,"ABCD");
 auto ram=std::find_if(candidates.begin(),candidates.end(),[](auto c){return c.address==ewram_base;});
 auto wrong=std::find_if(candidates.begin(),candidates.end(),[](auto c){return c.address==rom_base+0xc0;});
 CHECK(ram!=candidates.end()&&wrong!=candidates.end());
 CHECK(std::any_of(candidates.begin(),candidates.end(),[](auto c){return c.address==rom_base+0xc8&&c.encoding==TextEncoding::utf16le;}));
 auto result=replay_text_source(history,bus,cpu.state,*ram,"ABCD","ZBCD",{0,0,8,8});
 CHECK(result.preview&&result.preview->video().frame()[0]==0x5a);
 CHECK(result.read_pc==rom_base+12 && result.inside==1 && result.outside==0);
 CHECK(bus.video().frame()[0]==0x41&&bus.peek(ewram_base,1)==0x41);
 CHECK(!replay_text_source(history,bus,cpu.state,*wrong,"ABCD","ZBCD",{0,0,8,8}).preview);
 CHECK(!replay_text_source(history,bus,cpu.state,*ram,"ABCD","NO",{0,0,8,8}).preview);
 Bus rom_copy=bus;
 std::vector<uint8_t> patch{'Z','B','C','D'};
 CHECK(rom_copy.patch_rom(rom_base+0xc0,patch)&&rom_copy.peek(rom_base+0xc0,1)=='Z');
 CHECK(bus.peek(rom_base+0xc0,1)=='A');
 bus.patch_ram(ewram_base,1,'Q');
 CHECK(!replay_text_source(history,bus,cpu.state,*ram,"ABCD","ZBCD",{0,0,8,8}).preview);
 // A UTF-16LE source in ROM is edited in the detached cartridge copy.
 std::vector<uint8_t> wide_rom(0xe0);
 const uint32_t wide_code[]={0xe59f000c,0xe5d02000,0xe59f3008,0xe1c320b0,0xeafffffe,rom_base+0xc8,vram_base};
 for(unsigned n=0;n<std::size(wide_code);++n)for(unsigned j=0;j<4;++j)wide_rom[n*4+j]=uint8_t(wide_code[n]>>(8*j));
 for(unsigned n=0;n<4;++n)wide_rom[0xc8+2*n]="ABCD"[n];
 Bus wide(wide_rom);Cpu wide_cpu(wide);
 wide.write(io_base+0x20,2,256,0,0);wide.write(io_base+0x26,2,256,0,0);wide.write(io_base,2,0x403,0,0);
 TextHistory wide_history;wide_history.remember(wide,wide_cpu.state,0);
 while(wide.video().frames()==0)wide_cpu.step();
 auto matches=find_text_sources(wide,"ABCD");
 CHECK(matches.size()==1&&matches[0].encoding==TextEncoding::utf16le);
 auto wide_result=replay_text_source(wide_history,wide,wide_cpu.state,matches[0],"ABCD","ZBCD",{0,0,8,8});
 CHECK(wide_result.preview&&wide_result.preview->video().frame()[0]=='Z'&&wide.peek(rom_base+0xc8,1)=='A');
 CHECK(wide_result.preview->peek(rom_base+0xc9,1)==0);
 // A long normal session retains only the bounded window.
 Bus long_session({0,0,0,0});Cpu long_cpu(long_session);TextHistory bounded;
 for(unsigned f=0;f<250;++f){bounded.remember(long_session,long_cpu.state,0);long_session.advance(280896);}
 CHECK(bounded.inputs().size()<=TextHistory::window);
 CHECK(bounded.checkpoints().size()<=TextHistory::window/TextHistory::interval+1);
 bounded.clear();CHECK(bounded.inputs().empty()&&bounded.checkpoints().empty());
 // Short words need boundaries and context, not incidental substrings.
 std::vector<uint8_t> contextual(0x180);
 const std::string data="Brigand|Heap and stack collision|dragons and men|Mark";
 std::copy(data.begin(),data.end(),contextual.begin()+0xc0);
 Bus words(contextual);
 auto exact=find_text_sources(words,"and");
 CHECK(exact.size()==2);
 auto aligned=find_text_sources(words,"and","dragons","men");
 CHECK(aligned.size()==1&&aligned[0].context.find("dragons and men")!=std::string::npos);
 CHECK(find_text_sources(words,"and","ORIGINAL","misfit").empty());
 auto isolated=find_text_sources(words,"Mark","name",{});
 CHECK(isolated.size()==1&&!isolated[0].context_match);
 CHECK(aligned[0].context_match);
 // A pre-rendered caption is an observed decompressed raster, not a
 // source string. Match a synthetic two-row tile strip to the real frame.
 std::vector<uint8_t> raster_rom(0xc0);
 raster_rom.insert(raster_rom.end(),{0x10,0,2,0});
 std::vector<uint8_t> tiles(512);
 auto mark=[](int x,int y){return y>=2&&y<14&&x>2&&x<61&&((x/5+y/3)%3==0||y==7);};
 for(int y=0;y<16;++y)for(int x=0;x<64;++x)if(mark(x,y))
   tiles[((y/8)*8+x/8)*32+(y%8)*4+(x%8)/2]|=uint8_t(1<<(4*(x&1)));
 for(unsigned i=0;i<tiles.size();i+=8){raster_rom.push_back(0);raster_rom.insert(raster_rom.end(),tiles.begin()+i,tiles.begin()+i+8);}
 Bus raster(raster_rom);
 raster.write(io_base+0x20,2,256,0,0);raster.write(io_base+0x26,2,256,0,0);raster.write(io_base,2,0x403,0,0);
 for(int y=0;y<16;++y)for(int x=0;x<64;++x)if(mark(x,y))raster.write(vram_base+2*((y+60)*240+x+80),2,0x7fff,0,0);
 raster.advance(280896-raster.cycles()%280896);raster.advance(197120);
 const DecompressionEvent event{rom_base+0xc0,ewram_base,512,rom_base,0};
 auto evidence=find_pre_rendered_text(raster,std::span(&event,1),{80,60,144,76});
 CHECK(evidence&&evidence->source==rom_base+0xc0&&evidence->match_percent==100);
 CHECK(!find_pre_rendered_text(raster,std::span(&event,1),{10,10,74,26}));
 std::cout<<"Text source replay tests passed\n";
}
