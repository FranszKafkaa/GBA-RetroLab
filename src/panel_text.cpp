#include "internal/panel.hpp"
#include "internal/panel_paint.hpp"
#include <charconv>
#include <cctype>
#include <algorithm>

namespace retro {
using namespace panel_paint;

void Panel::close_text() {
    textOpen = textEditing = textValueEdit = textSharedEdit = textPreview = false;
    textInput.clear();
    textLab.pending.clear();
    textDirty = true;
}
void Panel::text_input(const char* input_text) {
    if (!textEditing || !input_text)
        return;
    std::string_view inserted(input_text);
    auto valid = [&](unsigned char c) {
        return textValueEdit ? bool(std::isxdigit(c)) : c >= 32 && c < 127;
    };
    if (textInput.size() + inserted.size() > (textValueEdit ? 4u : 30u) ||
        !std::all_of(inserted.begin(), inserted.end(), valid)) {
        textLab.status = "Input not inserted: ASCII / selection length limit.";
        return;
    }
    textInput += inserted;
}
bool Panel::text_key(SDL_Keycode key, Bus& bus) {
    if (!textOpen)
        return false;
    if (textEditing) {
        if (key == SDLK_ESCAPE) {
            textEditing = false;
            textInput.clear();
            textLab.cancel();
        } else if (key == SDLK_BACKSPACE) {
            if (!textInput.empty())
                textInput.pop_back();
        } else if (key == SDLK_RETURN) {
            bool prepared = false;
            if (textValueEdit) {
                unsigned value{};
                auto [end, error] = std::from_chars(textInput.data(), textInput.data() + textInput.size(), value, 16);
                if (error == std::errc{} && end == textInput.data() + textInput.size())
                    prepared = textLab.prepare_value(bus, value);
                else
                    textLab.status = "Enter a valid hexadecimal value.";
            } else {
                prepared = textSharedEdit ? textLab.prepare_text(bus, textInput) : textLab.prepare_isolated_text(bus, textInput);
            }
            textEditing = false;
            textPreview = prepared;
            textDirty = true;
        }
        return true;
    }
    if (!textLab.pending.empty()) {
        if (key == SDLK_RETURN) {
            textPreview = textLab.apply(bus);
            textDirty = true;
        } else if (key == SDLK_ESCAPE) {
            textLab.cancel();
            textPreview = false;
            textDirty = true;
        }
        return true;
    }
    switch (key) {
    case SDLK_LEFTBRACKET:
    case SDLK_RIGHTBRACKET:
        if (textLab.resize(bus, key == SDLK_LEFTBRACKET ? std::max(1u, textLab.length - 1) :
                                                       std::min(30u, textLab.length + 1))) {
            textPreview = false;
            textDirty = true;
        }
        return true;
    case SDLK_RETURN:
    case SDLK_S:
    case SDLK_V:
        if (!textLab.focus.valid()) {
            textLab.status = "First select a visible pixel.";
            return true;
        }
        textValueEdit = key == SDLK_V;
        textSharedEdit = key == SDLK_S;
        textInput.clear();
        textEditing = true;
        textLab.status = textValueEdit ? "Hex value: Enter previews, Esc cancels." :
            "Type replacement (ASCII; 1 character per 8x8 cell).";
        return true;
    case SDLK_U:
        textPreview = textLab.revert(bus);
        textDirty = true;
        return true;
    default:
        return false;
    }
}
void Panel::draw_text_selection(SDL_Renderer* r) const {
    if (!textLab.focus.valid())
        return;
    bool bitmap = textLab.focus.kind == Video::PixelKind::bitmap;
    int sx = bitmap ? (textLab.x / 8) * 8 : textLab.focus.rectifiable() ? textLab.focus.screen_x : textLab.x;
    int sy = bitmap ? (textLab.y / 8) * 8 : textLab.focus.rectifiable() ? textLab.focus.screen_y : textLab.y;
    int w = (bitmap || textLab.focus.rectifiable()) ? int(textLab.length) * 16 : 4;
    int h = (bitmap || textLab.focus.rectifiable()) ? 16 : 4;
    SDL_FRect rect{float(24 + extra / 2 + sx * 2), float(48 + sy * 2),
                   float(w), float(h)};
    color(r, textLab.pending.empty() ? teal : amber);
    SDL_RenderRect(r, &rect);
}
void Panel::draw_text(SDL_Renderer* r, const Bus& bus, const Coverage& cov) {
    auto message = [&](int x, int y, int c, const std::string& text) { label(r, x, y, c, text); };
    box(r, 534, 48, 562, 646, surface);
    message(550, 66, teal, "TEXT LAB / LIVE VIDEO MEMORY");
    message(550, 88, muted, "Click an opaque glyph. No ROM-specific text tables.");
    message(550, 108, muted, "The source is the rendered pixel, not necessarily the original string.");
    const auto& s = textLab.focus;
    if (!s.valid()) {
        message(550, 160, amber, "CLICK A CHARACTER OR ANY VISIBLE PIXEL");
        message(550, 184, ink, "BG / OBJ / AFFINE / BITMAP sources are identified");
        message(550, 204, ink, "from the actual PPU output. [ ] extends a tiled row.");
        message(550, 228, muted, "Text preview changes are temporary; game may redraw.");
    } else {
        using K = Video::PixelKind;
        std::string kind = s.kind == K::object ? "OBJ " + num((s.reference - oam_base - 4) / 8) :
                           s.kind == K::bitmap ? "BITMAP BG" + num(s.layer) :
                           (s.kind == K::affine ? "AFFINE BG" : "BG") + num(s.layer);
        message(550, 142, ink, kind + "    " + num(s.bpp) + "BPP   PIXEL (" +
                num(textLab.x) + "," + num(textLab.y) + ")");
        message(550, 164, muted, "MAP / OAM / PIXEL REF");
        message(820, 164, teal, addr(s.reference));
        message(550, 186, muted, "GRAPHIC DATA");
        message(820, 186, teal, addr(s.graphic));
        message(550, 208, muted, "PIXEL BYTE ADDRESS");
        message(820, 208, teal, addr(s.pixel));
        message(550, 230, muted, "PALETTE INDEX");
        message(820, 230, ink, s.bpp == 16 ? "RGB555" : num(s.palette));
        message(550, 252, muted, "TILE / STYLE");
        message(820, 252, ink, addr(s.entry));
        auto evidence = [&](int y, uint32_t at, const char* name) {
            auto ev = cov.video_write(at);
            message(550, y, muted, name);
            bool valid = tracking && ev.valid && bus.peek(at & ~1u, 2) == ev.value;
            if (!valid) { message(820, y, amber, "UNKNOWN / STALE"); return; }
            message(820, y, blue, addr(ev.pc) + (ev.channel >= 0 ? " DMA" + num(ev.channel) : " CPU"));
            if (ev.source)
                message(550, y + 20, teal, "DIRECT DMA SOURCE " + addr(ev.source));
        };
        evidence(280, s.reference, "LAST REF WRITE PC");
        evidence(326, s.pixel, "LAST PIXEL WRITE PC");
        message(550, 370, ink, "CELLS " + num(textLab.cells.size()) + "  FRAME " + num(textLab.selected_frame) +
                (textLab.selected_frame == bus.video().frames() ? "  [ / ] EXTEND" : "  STALE: CLICK AGAIN"));
        for (unsigned i = 0; i < std::min<size_t>(textLab.cells.size(), 6); ++i) {
            const auto& cell = textLab.cells[i];
            message(550, 392 + int(i) * 18, muted, num(i + 1) + "  " + addr(cell.reference));
            message(780, 392 + int(i) * 18, teal, "VRAM " + addr(cell.graphic));
        }
    }
    box(r, 550, 518, 530, 56, active);
    if (textEditing) {
        message(560, 526, amber, textValueEdit ? "HEX VALUE / ENTER TO PREVIEW" : (textSharedEdit ? "SHARED EDIT / ENTER PREVIEW" : "ISOLATED ASCII TEXT / ENTER PREVIEW"));
        message(560, 548, ink, textInput + "_");
    } else if (!textLab.pending.empty()) {
        message(560, 526, amber, "CURRENT-REG PREVIEW / ENTER APPLY / ESC CANCEL");
        message(560, 548, ink, num(textLab.pending.size()) + " halfwords; " +
                num(textLab.shared_uses) + " other visible tile uses");
    } else {
        message(560, 526, ink, "ENTER ISOLATED TEXT   S SHARED   V HEX VALUE");
        message(560, 548, muted, "U  UNDO LAST EDIT     N  FRAME     SPACE  RUN");
    }
    std::string status = textLab.status;
    for (int line = 0; line < 3 && !status.empty(); ++line) {
        size_t n = std::min<size_t>(65, status.size());
        if (n < status.size()) {
            auto split = status.rfind(' ', n);
            if (split > 0 && split != std::string::npos) n = split + 1;
        }
        message(550, 588 + line * 18, amber, status.substr(0, n));
        status.erase(0, n);
    }
    message(550, 650, muted, "Shared VRAM graphics can change other screen positions.");
    message(550, 670, muted, "Original ROM text/encoding: unknown until traced.");
}
} // namespace retro
