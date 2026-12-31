#pragma once
#include <SDL3/SDL.h>

namespace retro::studio_keys {
// Single letters avoid dedicated function keys on compact Mac keyboards.
inline constexpr SDL_Keycode player_ram = SDLK_D;
inline constexpr SDL_Keycode trace = SDLK_H;
inline constexpr SDL_Keycode step_instruction = SDLK_E;
inline constexpr SDL_Keycode capture_png = SDLK_K;
} // namespace retro::studio_keys
