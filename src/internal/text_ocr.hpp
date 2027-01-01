#pragma once
#include "retrolab/text_lab.hpp"
#include <string>
#include <vector>
namespace retro {
struct RecognizedWord {
    std::string text;
    TextBounds bounds;
    float confidence{};
};
bool text_ocr_available();
std::vector<RecognizedWord> recognize_words(const Video::Frame&, bool accurate=true);
const RecognizedWord* word_at(const std::vector<RecognizedWord>&, int x, int y);
} // namespace retro
