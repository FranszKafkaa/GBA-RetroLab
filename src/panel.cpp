#include "internal/panel.hpp"
#include "internal/studio_keys.hpp"
#include <algorithm>
#include <charconv>

#include "internal/panel_paint.hpp"

namespace retro {
using namespace panel_paint;

void Panel::reset_for_rom(bool keep_breakpoint) {
    report = {};
    timeRequest.reset();
    timeEditing=timeInspect=false;timeWatch.reset();timeWatchStatus.clear();
    resourcePixel={};
    clear_mod_selection();
    resourcePart=resourceByte=resourceNode=0;
    audioClip.discontinuity();
    audioStatus.clear();
    textLab = {};
    reset_text_ocr();
    textEditing = textValueEdit = textSharedEdit = textPreview = textDirty = false;
    textInput.clear();
    tracked = {};
    manualScan = false;
    actorIndex = 0;
    if (!keep_breakpoint)
        breakpoint.reset();
    manual = editing = false;
    cell = selection = page = 0;
    reset_preview();
    pinned = -1;
    pickPending = false;
    search = {};
    ramPage = 0;
    ramStatus.clear();
    watch[0] = watch[1] = {};
    axis = 0;
    target = {};
}

void Panel::reset_preview() {
    source = Source::automatic;
    sprite = 0;
    zoom = false;
}
void Panel::switch_source() {
    gallery = !gallery;
    source = gallery ? Source::sprites : Source::rom;
    zoom = false;
}
bool Panel::key(SDL_Keycode key, const Cpu& cpu, Bus& bus, Coverage& coverage) {
    if (editing) {
        if (key == SDLK_ESCAPE)
            editing = false;
        else if (key == SDLK_BACKSPACE) {
            if (!input.empty())
                input.pop_back();
        } else if (key == SDLK_RETURN && !input.empty()) {
            std::from_chars(input.data(), input.data() + input.size(), address, 16);
            thumb = (cpu.state.cpsr & 32) || (address & 1);
            address &= thumb ? ~1u : ~3u;
            manual = true;
            editing = false;
        } else if (input.size() < 8 && ((key >= '0' && key <= '9') || (key >= 'a' && key <= 'f')))
            input += char(key);
        return true;
    }
    if (key == studio_keys::player_ram) {
        ramOpen = !ramOpen;
        playerOpen = true;
        return true;
    }
    if (ramOpen && key == SDLK_TAB) {
        manualScan = !manualScan;
        return true;
    }
    if (ramOpen && key == SDLK_Q && !report.actors.empty()) {
        actorIndex = (actorIndex + 1) % report.actors.size();
        pinned = -1;
        return true;
    }
    if (ramOpen && (key == SDLK_PAGEUP || key == SDLK_PAGEDOWN)) {
        ram_click(key == SDLK_PAGEUP ? 550 : 965, 660, bus);
        return true;
    }
    auto matches = coverage.matches(cell);
    switch (key) {
    case SDLK_L:
        playerOpen = !playerOpen;
        break;
    case SDLK_U:
        pinned = -1;
        playerOpen = true;
        pickPending = false;
        break;
    case SDLK_G:
        editing = true;
        input.clear();
        break;
    case SDLK_C:
        manual = false;
        break;
    case SDLK_B:
        if (breakpoint == base(cpu))
            breakpoint.reset();
        else
            breakpoint = base(cpu);
        break;
    case SDLK_DELETE:
        breakpoint.reset();
        break;
    case SDLK_T:
        address = base(cpu);
        thumb = step(cpu) == 4;
        manual = true;
        address &= thumb ? ~1u : ~3u;
        break;
    case studio_keys::trace:
        coverage.pause();
        tracking = !tracking;
        bus.set_trace(tracking ? &coverage : nullptr);
        break;
    case SDLK_LEFTBRACKET:
        if (selection)
            --selection;
        page = 0;
        reset_preview();
        break;
    case SDLK_RIGHTBRACKET:
        if (selection + 1 < matches.size())
            ++selection;
        page = 0;
        reset_preview();
        break;
    case SDLK_PAGEUP:
        if (page)
            --page;
        break;
    case SDLK_PAGEDOWN:
        if (selection < matches.size()) {
            auto& row = coverage.row(matches[selection]);
            if ((page + 1) * 64 < row.end - std::max(row.start, cell * coverage.stride()))
                ++page;
        } else if ((page + 1) * 64 <
                   std::min(coverage.stride(), coverage.size() - cell * coverage.stride()))
            ++page;
        break;
    case SDLK_M:
        switch_source();
        break;
    case SDLK_COMMA:
    case SDLK_PERIOD:
        if (gallery && spriteCount) {
            unsigned delta = zoom ? 1 : 6;
            unsigned pages = (spriteCount + delta - 1) / delta;
            sprite = ((sprite / delta + (key == SDLK_PERIOD ? 1 : pages - 1)) % pages) * delta;
        }
        break;
    case SDLK_V:
        source = Source::rom;
        if (gallery) {
            gallery = false;
            preview.format = Format::tile4;
            break;
        }
        preview.format = Format((unsigned(preview.format) + 1) % 4);
        break;
    case SDLK_P:
        if (gallery)
            break;
        preview.bank = (preview.bank + 1) % 16;
        break;
    case SDLK_J:
        if (gallery)
            break;
        preview.object = !preview.object;
        break;
    default:
        return false;
    }
    return true;
}
void Panel::click(int x, int y, const Cpu& cpu, const Coverage& coverage, Bus& bus, bool extend) {
    if (modOpen) {click_mod(x,y,bus,coverage);return;}
    if (resourceOpen) {click_resource(x,y,bus,coverage);return;}
    if (audioOpen) return;
    if (textOpen) {
        sourceDecompressions.assign(coverage.decompressions().begin(),coverage.decompressions().end());
        click_text(x,y,bus,extend); return;
    }
    if (x >= 24 && x < 504 + extra && y >= 48 && y < 368) {
        pickX = (x - 24) / 2 - extra / 4;
        pickY = (y - 48) / 2;
        pickPending = playerOpen = true;
        return;
    }
    if (x >= 24 && x < 504 + extra && y >= 615 && y < 695 && playerOpen) {
        ramOpen = !ramOpen;
        return;
    }
    if (x >= 528 && x < 528 + extra)
        return;
    if (x >= 528 + extra)
        x -= extra;
    if (x >= 528 && ramOpen) {
        ram_click(x, y, bus);
        return;
    }
    if (x >= map_x && x < map_x + 512 && y >= map_y && y < map_y + 96) {
        unsigned i = (y - map_y) / 12 * 64 + (x - map_x) / 8;
        if (i * coverage.stride() < coverage.size()) {
            cell = i;
            selection = page = 0;
            reset_preview();
        }
    } else if (x >= map_x && x < 1080 && y >= rows_y && y < rows_y + 80) {
        unsigned i = selection / 4 * 4 + (y - rows_y) / 20;
        if (i < coverage.matches(cell).size()) {
            selection = i;
            page = 0;
            reset_preview();
        }
    } else if (x >= 548 && x < 788 && y >= 402 && y < 435) {
        switch_source();
    } else if (x >= 548 && x < 788 && y >= 438 && y < 598) {
        if (gallery) {
            unsigned hit = (sprite / 6) * 6 + (y - 438) / 80 * 3 + (x - 548) / 80;
            if (zoom)
                zoom = false;
            else if (hit < spriteCount) {
                sprite = hit;
                zoom = true;
            }
        } else
            preview.format = Format((unsigned(preview.format) + 1) % 4);
    } else if (x >= 24 && x < 504 && y >= code_y && y < code_y + (playerOpen ? 80 : 160)) {
        auto pc = base(cpu) + ((y - code_y) / 20) * step(cpu);
        if (breakpoint == pc)
            breakpoint.reset();
        else
            breakpoint = pc;
    }
}
void Panel::draw_processor(SDL_Renderer* r, const Cpu& cpu, const Bus& bus, const Coverage& cov) {
    auto text = [&](int x, int y, int c, const std::string& s) { label(r, x, y, c, s); };
    const auto& state = cpu.state;
    box(r, 24, 382, 480, 109, surface);
    text(36, 393, teal, "CPU  /  " + std::string(state.cpsr & 32 ? "THUMB" : "ARM"));
    text(292, 393, muted, "CPSR  " + addr(state.cpsr));
    for (int i = 0; i < 16; ++i) {
        auto name = i == 15 ? "PC" : i == 14 ? "LR" : i == 13 ? "SP" : "R" + num(i);
        int x = 36 + 116 * (i % 4), y = 417 + 18 * (i / 4);
        text(x, y, muted, name);
        text(x + 32, y, i == 15 ? teal : ink, addr(state.r[i]));
    }
    text(24, 510, editing ? amber : teal,
         editing ? "GOTO  " + input + "_"
                 : "DISASSEMBLY   /   " + std::string(step(cpu) == 4 ? "ARM" : "THUMB"));
    text(272, 510, breakpoint ? pink : muted,
         breakpoint ? "BREAK  " + addr(*breakpoint) : "CLICK ROW TO BREAK");
    for (int i = 0; i < (playerOpen ? 4 : 8); ++i) {
        unsigned pc = base(cpu) + i * step(cpu);
        int y = code_y + 20 * i;
        if (pc == state.r[15])
            box(r, 24, y, 480, 18, active);
        if (breakpoint == pc)
            box(r, 25, y + 3, 4, 12, pink);
        text(36, y + 5, pc == state.r[15] ? teal : muted, addr(pc));
        bool seen = pc >= rom_base && pc < 0x0e000000 && (pc & 0x1ffffff) < cov.size() &&
                    (cov.flags(pc & 0x1ffffff) & Coverage::code);
        text(119, y + 5, seen ? ink : muted, assembly(bus, pc, step(cpu)).substr(0, 43));
        if (!seen)
            text(467, y + 5, amber, "?");
    }
}

void Panel::draw(SDL_Renderer* r, SDL_Texture* texture, const Cpu& cpu, const Bus& bus,
                 const Coverage& cov, const Timeline& timeline, bool paused) {
    auto text = [&](int x, int y, int c, const std::string& s) { label(r, x, y, c, s); };
    const auto& state = cpu.state;
    box(r, 0, 0, width + extra, height, 0x0c1421);
    box(r, 24, 18, 8, 14, teal);
    text(44, 21, ink, modOpen ? "RETROLAB   /   RETROMOD" : timeOpen ? "RETROLAB   /   TIME TRAVEL" : resourceOpen ? "RETROLAB   /   RESOURCE LAB" : audioOpen ? "RETROLAB   /   AUDIO EXPLORER" : textOpen ? "RETROLAB   /   TEXT LAB" : "RETROLAB   /   DEBUGGER");
    text(289, 21, paused ? amber : teal, paused ? "PAUSED" : "RUNNING");
    text(384, 21, muted, "FRAME " + num(bus.video().frames()));
    text(552, 21, muted, "CYCLE " + num(bus.cycles()));
    text(754, 21, muted, "INSTRUCTIONS " + num(state.instructions));
    text(1002, 21, tracking ? teal : pink, tracking ? "TRACE ON" : "TRACE OFF");
    SDL_FRect screen{24, 48, float(480 + extra), 320};
    SDL_FRect frameSource{0, 0, float(240 + extra / 2), 160};
    SDL_RenderTexture(r, texture, &frameSource, &screen);
    draw_processor(r, cpu, bus, cov);
    if(modOpen) {
        if(resourcePixel.valid()) {
            SDL_FRect cursor{float(24+extra/2+2*resourceX),float(48+2*resourceY),3,3};
            color(r,teal);SDL_RenderRect(r,&cursor);
        }
        SDL_Rect right{extra,0,width,height};
        SDL_SetRenderViewport(r,&right);
        draw_mod(r);
    } else if(timeOpen) {
        SDL_Rect right{extra,0,width,height};
        SDL_SetRenderViewport(r,&right);
        draw_time(r,timeline);
    } else if (resourceOpen) {
        if(resourcePixel.valid()) {
            SDL_FRect cursor{float(24+extra/2+2*resourceX),float(48+2*resourceY),3,3};
            color(r,teal);SDL_RenderRect(r,&cursor);
        }
        SDL_Rect right{extra, 0, width, height};
        SDL_SetRenderViewport(r, &right);
        draw_resource(r,bus,cov);
    } else if (audioOpen) {
        SDL_Rect right{extra, 0, width, height};
        SDL_SetRenderViewport(r, &right);
        draw_audio(r,bus);
    } else if (textOpen) {
        draw_text_selection(r);
        SDL_Rect right{extra, 0, width, height};
        SDL_SetRenderViewport(r, &right);
        draw_text(r, bus, cov);
    } else {
        auto currentSprites = bus.video().sprites();
        update_player_target(bus, currentSprites);
        if (playerOpen)
            draw_player(r, texture, bus);
        SDL_Rect right{extra, 0, width, height};
        SDL_SetRenderViewport(r, &right);
        if (ramOpen)
            draw_ram(r, bus);
        else
            draw_coverage(r, bus, cov, currentSprites);
    }
    SDL_SetRenderViewport(r, nullptr);
    if(modOpen) {
        text(24,718,ink,"SHIFT+M RETROMOD   CLICK PIXEL / PALETTE / TILE   U UNDO   J REDO   L IMPORT   V EXPORT BPS");
        text(24,742,muted,"1/2 RED   3/4 GREEN   5/6 BLUE   P PLAY MODDED COPY   C RESET   N FRAME   SPACE RUN");
    } else if(timeOpen) {
        text(24,718,ink,"SHIFT+B TIME TRAVEL   [ ] FRAME   , . 30 FRAMES   HOME / END   CLICK TIMELINE");
        text(24,742,muted,"SPACE RUN (BRANCH)   N STEP FRAME   E INSTRUCTION   I CLOSE");
    } else if(resourceOpen) {
        text(24,718,ink,"SHIFT+R RESOURCE LAB   CLICK PIXEL / DATA / MAP / PALETTE / CHAIN NODE");
        text(24,742,muted,"J OTHER BYTE   CLICK ROM NODE TO OPEN COVERAGE   N FRAME   SPACE RUN   I CLOSE");
    } else if (audioOpen) {
        text(24, 718, ink, "SHIFT+A AUDIO LAB   SPACE RECORD/PAUSE   P PLAY/STOP   J LOOP   V EXPORT WAV   C CLEAR");
        text(24, 742, muted, "Y MUTE GAME   F PLAYBACK FILTER   N STEP FRAME   I CLOSE   K PNG");
    } else if (textOpen) {
        text(24, 718, ink, "T TEXT LAB   CLICK WORD   B VISUAL   C CELLS   G DETAILS   ENTER VERIFY/APPLY   U UNDO");
        text(24, 742, muted, "N NEXT FRAME   SPACE RUN   SHIFT+T ARM/THUMB   I DEBUGGER   D PLAYER RAM   K PNG");
    } else {
        text(24, 718, ink,
             "D PLAYER RAM   T TEXT LAB   SHIFT+A AUDIO   SHIFT+R RESOURCES   SHIFT+M MOD   L PANEL   I DISPLAY   W SIZE   SPACE RUN   E STEP   N FRAME   G ADDRESS");
        text(24, 742, muted,
             "B BREAKPOINT   DEL CLEAR   R RESTART   H TRACE   O OPEN   K PNG   M SOURCE   V FORMAT   SHIFT+T ARM/THUMB");
    }
}
} // namespace retro
