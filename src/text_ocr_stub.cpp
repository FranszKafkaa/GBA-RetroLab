#include "internal/text_ocr.hpp"
namespace retro {
bool text_ocr_available() { return false; }
std::vector<RecognizedWord> recognize_words(const Video::Frame&, bool) { return {}; }
} // namespace retro
