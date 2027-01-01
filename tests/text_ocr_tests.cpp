#include "../src/internal/text_ocr.hpp"
#include <iostream>
using namespace retro;
#define CHECK(x) do { if(!(x)) throw std::runtime_error("Failed: " #x); } while(false)
int main() {
    std::vector<RecognizedWord> mock{{"ONE",{10,20,30,32},.9f},{"TWO",{40,20,60,32},.9f}};
    CHECK(word_at(mock,18,24) && word_at(mock,18,24)->text=="ONE");
    CHECK(word_at(mock,49,24) && word_at(mock,49,24)->text=="TWO");
    CHECK(!word_at(mock,35,24));
    if (!text_ocr_available()) return 0;
    Video::Frame frame{};
    // Original block letters for START, at a typical tall GBA menu size.
    const unsigned glyphs[5][7]={{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},
                                {14,17,17,31,17,17,17},{30,17,17,30,20,18,17},{31,4,4,4,4,4,4}};
    for (unsigned n=0;n<5;++n) for(unsigned y=0;y<7;++y) for(unsigned x=0;x<5;++x)
        if(glyphs[n][y]&(1<<(4-x))) for(int dy=0;dy<2;++dy) for(int dx=0;dx<2;++dx)
            frame[(65+2*y+dy)*240+56+12*n+2*x+dx]=0x7fff;
    auto words=recognize_words(frame);
    for(auto& w:words) std::cout<<w.text<<" ["<<w.bounds.left<<","<<w.bounds.top<<","<<w.bounds.right<<","<<w.bounds.bottom<<"] "<<w.confidence<<"\n";
    auto found=word_at(words,81,72);
    CHECK(found && found->text=="START");
}
