#include "retrolab/text_lab.hpp"
#include <iostream>
#include <algorithm>

using namespace retro;
#define CHECK(x) do { if (!(x)) throw std::runtime_error("Failed: " #x); } while (false)
void setup(Bus& bus) {
    auto write = [&](unsigned a, unsigned v) { bus.write(a, 2, v, rom_base, 0); };
    bus.set_pixel_capture(true);
    write(io_base + 8, 0x100);
    write(palette_base + 2, 0x7fff);
    write(vram_base + 2048, 1);
    write(vram_base + 2050, 2);
    for (unsigned i = 0; i < 32; i += 2) {
        write(vram_base + 32 + i, 0x1111);
        write(vram_base + 64 + i, 0x1111);
    }
    write(io_base, 0x100);
    bus.advance(280896 - bus.cycles() % 280896);
    bus.advance(197120);
}
int main() {
    Bus bus({0,0,0,0});
    Coverage coverage(bus.rom_size());
    bus.set_trace(&coverage);
    setup(bus);
    TextLab lab;
    auto cycle = bus.cycles();
    CHECK(lab.select(bus, 1, 1));
    CHECK(lab.focus.graphic == vram_base + 32);
    auto write = coverage.video_write(lab.focus.graphic);
    CHECK(write.valid && write.pc == rom_base && write.value == 0x1111);
    CHECK(lab.resize(bus, 2) && lab.cells.size() == 2);
    CHECK(lab.prepare_text(bus, "AB"));
    CHECK(!lab.pending.empty() && bus.peek(vram_base + 32,2) == 0x1111);
    CHECK(lab.apply(bus));
    CHECK(bus.peek(vram_base + 32,2) != 0x1111);
    CHECK(bus.cycles() == cycle);
    CHECK(lab.revert(bus) && bus.peek(vram_base + 32,2) == 0x1111);
    CHECK(lab.prepare_value(bus, 3) && lab.apply(bus));
    CHECK(bus.peek(vram_base + 2048,2) == 3);
    CHECK(lab.revert(bus) && bus.peek(vram_base + 2048,2) == 1);
    CHECK(!lab.prepare_text(bus, "ABC"));
    CHECK(lab.prepare_text(bus, "AB"));
    bus.patch_video_halfword(vram_base + 32, 0x2222);
    CHECK(!lab.apply(bus)); // stale preview cannot overwrite the game
    CHECK(bus.peek(vram_base + 32,2) == 0x2222);
    CHECK(bus.peek(vram_base + 64,2) == 0x1111);
    // A direct DMA copy from RAM is evidence; arbitrary CPU reads are not.
    bus.write(ewram_base,2,0x5678,rom_base,0);
    bus.write(io_base+0xd4,4,ewram_base,rom_base,0);
    bus.write(io_base+0xd8,4,vram_base+160,rom_base,0);
    bus.write(io_base+0xdc,4,0x80000001,rom_base,0);
    bus.service_dma(rom_base,0);
    auto dma = coverage.video_write(vram_base+160);
    CHECK(dma.valid && dma.channel == 3 && dma.source == ewram_base && dma.value == 0x5678);
    // Conflicting edits to a shared glyph must never partially apply.
    Bus alias({0,0,0,0}); setup(alias);
    alias.write(vram_base+2050,2,1,0,0);
    alias.write(vram_base+2052,2,1,0,0);
    alias.advance(280896);
    TextLab shared;
    CHECK(shared.select(alias,1,1) && shared.resize(alias,2));
    CHECK(!shared.prepare_text(alias,"AB") && shared.pending.empty());
    CHECK(shared.prepare_isolated_text(alias,"AB") && shared.apply(alias));
    CHECK(alias.peek(vram_base+2048,2)!=1 && alias.peek(vram_base+2050,2)!=1);
    CHECK(alias.peek(vram_base+2048,2)!=alias.peek(vram_base+2050,2));
    CHECK(alias.peek(vram_base+2052,2)==1 && alias.peek(vram_base+32,2)==0x1111);
    CHECK(shared.revert(alias) && alias.peek(vram_base+2048,2)==1);
    CHECK(shared.prepare_text(alias,"AA") && shared.shared_uses >= 1);
    CHECK(shared.apply(alias));
    alias.patch_video_halfword(vram_base+32,0x3333);
    CHECK(!shared.revert(alias) && alias.peek(vram_base+32,2)==0x3333);
    // Transparent cells in a regular BG still have actual map references.
    Bus blank({0,0,0,0}); setup(blank);
    blank.write(vram_base+2050,2,3,0,0);
    blank.advance(280896);
    TextLab line;
    CHECK(line.select(blank,1,1) && line.resize(blank,2));
    CHECK(line.cells[1].graphic == vram_base+96);
    CHECK(line.prepare_text(blank,"AB") && line.apply(blank));
    CHECK(blank.peek(vram_base+96,2)!=0);
    // Bitmap text insertion targets the real framebuffer pixels, not an overlay.
    Bus bmp({0,0,0,0}); bmp.set_pixel_capture(true);
    bmp.write(io_base+0x20,2,256,0,0);
    bmp.write(io_base+0x26,2,256,0,0);
    bmp.write(io_base,2,0x403,0,0);
    bmp.write(vram_base+2,2,0x7fff,0,0); // clicked foreground
    bmp.advance(280896 - bmp.cycles()%280896);
    bmp.advance(197120);
    TextLab bitmap;
    CHECK(bitmap.select(bmp,1,0) && bitmap.resize(bmp,2));
    CHECK(bitmap.prepare_text(bmp,"HI") && bitmap.apply(bmp));
    CHECK(bmp.peek(vram_base+2,2) == 0x7fff);
    CHECK(bmp.peek(vram_base+2*(240*3+3),2) == 0x7fff);
    CHECK(bitmap.revert(bmp) && bmp.peek(vram_base+2*(240*3+3),2) == 0);
    // Text composed of OBJ tiles, common for menu and HUD text.
    Bus obj({0,0,0,0}); obj.set_pixel_capture(true);
    for(unsigned i=0;i<128;++i) obj.write(oam_base+8*i,2,512,0,0);
    obj.write(oam_base,2,0x4000,0,0); // horizontal
    obj.write(oam_base+2,2,0x4000,0,0); // 32x8
    obj.write(oam_base+4,2,0,0,0);
    obj.write(palette_base+2*257,2,0x7fff,0,0);
    for(unsigned i=0;i<128;i+=2) obj.write(vram_base+0x10000+i,2,0x1111,0,0);
    obj.write(io_base,2,0x1040,0,0); // OBJ 1D mapping
    obj.advance(280896 - obj.cycles()%280896); obj.advance(197120);
    TextLab sprite;
    CHECK(sprite.select(obj,1,1) && sprite.resize(obj,4));
    CHECK(sprite.focus.kind == Video::PixelKind::object);
    CHECK(sprite.prepare_text(obj,"EVA") && sprite.apply(obj));
    CHECK(obj.peek(vram_base+0x10000,2)!=0x1111);
    CHECK(sprite.revert(obj));
    CHECK(sprite.prepare_isolated_text(obj,"EVA") && sprite.apply(obj));
    CHECK(obj.peek(oam_base+4,2)!=0 && obj.peek(vram_base+0x10000,2)==0x1111);
    CHECK(sprite.revert(obj) && obj.peek(oam_base+4,2)==0);
    obj.advance(280896);
    CHECK(!sprite.prepare_text(obj,"NO")); // must select the current frame
    // A word spans partial tiles in both rows; never touch pixels outside it.
    Bus words({0,0,0,0}); setup(words);
    words.write(vram_base + 2048 + 64, 2, 1, 0, 0);
    words.write(vram_base + 2050 + 64, 2, 2, 0, 0);
    words.advance(280896);
    TextLab word;
    CHECK(word.select_word(words, {2,2,14,14}, 3,4));
    CHECK(word.cells.size() == 4 && word.word_bounds.has_value());
    auto before = words.video().preview_frame();
    CHECK(!word.prepare_isolated_text(words, "TOOLONG"));
    CHECK(word.pending.empty());
    CHECK(word.prepare_isolated_text(words, "HI") && word.apply(words));
    auto after = words.video().preview_frame();
    CHECK(after != before);
    for (int y=0;y<160;++y) for (int x=0;x<240;++x)
        if (x<2 || x>=14 || y<2 || y>=14)
            CHECK(before[y*240+x] == after[y*240+x]);
    CHECK(word.revert(words) && words.video().preview_frame() == before);
    CHECK(word.select(words,3,4) && !word.word_bounds);
    CHECK(!word.select_word(words, {-1,2,14,14},3,4));
    // Transparent pixels in a nonzero palette bank do not have a bank in
    // their rendered color index; the map entry still identifies it.
    Bus banked({0,0,0,0}); setup(banked);
    banked.write(vram_base+2048,2,0xa001,0,0);
    banked.write(vram_base+2050,2,0xa002,0,0);
    banked.write(vram_base+32,2,0x1100,0,0);
    banked.write(palette_base+2*161,2,0x7fff,0,0);
    banked.advance(280896);
    TextLab banked_word;
    CHECK(banked_word.select_word(banked,{0,0,16,8},3,0));
    CHECK(banked_word.prepare_isolated_text(banked,"HI"));
    // Whole word crosses two neighboring sprites and transparent gaps.
    Bus sprites({0,0,0,0}); sprites.set_pixel_capture(true);
    for(unsigned i=0;i<128;++i) sprites.write(oam_base+8*i,2,512,0,0);
    for(unsigned i=0;i<2;++i) {
        sprites.write(oam_base+8*i,2,0,0,0); // 16x16 square
        sprites.write(oam_base+8*i+2,2,0x4000+16*i,0,0);
        sprites.write(oam_base+8*i+4,2,4*i,0,0);
    }
    sprites.write(palette_base+2*257,2,0x7fff,0,0);
    for(unsigned i=0;i<256;i+=2) sprites.write(vram_base+0x10000+i,2,0x1100,0,0);
    sprites.write(io_base,2,0x1040,0,0);
    sprites.advance(280896-sprites.cycles()%280896); sprites.advance(197120);
    TextLab sprite_word;
    CHECK(sprite_word.select_recognized_word(sprites,{2,2,30,14},4,5));
    CHECK(sprite_word.cells.size()==8 && sprite_word.focus.kind==Video::PixelKind::object);
    auto sprite_before=sprites.video().preview_frame();
    CHECK(sprite_word.prepare_isolated_text(sprites,"STOP") && sprite_word.apply(sprites));
    auto sprite_after=sprites.video().preview_frame();
    CHECK(sprite_after!=sprite_before);
    for(int y=0;y<160;++y) for(int x=0;x<240;++x)
        if(!TextBounds{2,2,30,14}.contains(x,y)) CHECK(sprite_before[y*240+x]==sprite_after[y*240+x]);
    CHECK(sprite_word.revert(sprites)&&sprites.video().preview_frame()==sprite_before);
    // Dense, antialiased light lettering must not use the dark background
    // as ink simply because the foreground fills most of the OCR box.
    Bus dense({0,0,0,0}); setup(dense);
    dense.write(vram_base+2048,2,0xa001,0,0);
    dense.write(vram_base+2050,2,0xa002,0,0);
    dense.write(palette_base+2*161,2,0x7fff,0,0);
    dense.write(palette_base+2*175,2,0,0,0);
    for(unsigned tile:{1u,2u}) for(unsigned i=0;i<32;i+=2)
        dense.write(vram_base+tile*32+i,2,(i<4||i>=28)?0xffff:0x1111,0,0);
    dense.advance(280896);
    TextLab dense_word;
    CHECK(dense_word.select_recognized_word(dense,{0,0,16,8},4,0));
    CHECK(dense_word.focus.palette==161);
    CHECK(dense_word.prepare_isolated_text(dense,"HI")&&dense_word.apply(dense));
    auto dense_output=dense.video().preview_frame();
    CHECK(std::count(dense_output.begin(),dense_output.end(),uint16_t(0x7fff))>0);
    CHECK(dense_word.revert(dense));
    // Refuse a nonempty replacement that renders entirely invisible.
    dense.write(palette_base+2*161,2,0,0,0);
    dense.advance(280896);
    TextLab invisible;
    CHECK(invisible.select_word(dense,{0,0,16,8},4,3));
    CHECK(!invisible.prepare_isolated_text(dense,"HI")&&invisible.pending.empty());

    std::cout << "text lab tests passed\n";
}
