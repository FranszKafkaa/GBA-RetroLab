#include "internal/text_ocr.hpp"
namespace retro {
const RecognizedWord* word_at(const std::vector<RecognizedWord>& words,int x,int y) {
    for (const auto& word:words)
        if(word.bounds.contains(x,y)) return &word;
    return nullptr;
}
} // namespace retro
