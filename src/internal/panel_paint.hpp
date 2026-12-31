#pragma once
#include "panel.hpp"

namespace retro::panel_paint {
inline constexpr int ink = 0xe4edf7, muted = 0x9caec8, teal = 0x50dfc5, blue = 0x70a8ff,
                     amber = 0xffc46b, pink = 0xff879f, surface = 0x162132, active = 0x253e54,
                     empty = 0x303d51;
inline constexpr int map_x = 552, map_y = 106, rows_y = 282, code_y = 535;
inline void color(SDL_Renderer* r, int c) {
    SDL_SetRenderDrawColor(r, c >> 16, (c >> 8) & 255, c & 255, 255);
}
inline void box(SDL_Renderer* r, int x, int y, int w, int h, int c) {
    SDL_FRect rect{float(x), float(y), float(w), float(h)};
    color(r, c);
    SDL_RenderFillRect(r, &rect);
}
inline void label(SDL_Renderer* r, int x, int y, int c, const std::string& text) {
    color(r, c);
    SDL_RenderDebugText(r, x, y, text.c_str());
}
inline std::string addr(unsigned a) {
    return hex(a).substr(2);
}
inline std::string num(uint64_t n) {
    return std::to_string(n);
}
inline int tint(unsigned kind) {
    return kind == Coverage::code       ? blue
           : kind == Coverage::data     ? amber
           : kind == Coverage::transfer ? teal
           : kind                       ? pink
                                        : empty;
}
inline std::string assembly(const Bus& bus, unsigned pc, unsigned step) {
    try {
        auto op = bus.peek(pc, step);
        return disassemble(step == 4 ? decode_arm(op) : decode_thumb(uint16_t(op)));
    } catch (const std::runtime_error&) {
        return "----";
    }
}
} // namespace retro::panel_paint
