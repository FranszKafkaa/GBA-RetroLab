#pragma once
#include "retrolab/discovery.hpp"
#include "retrolab/text_lab.hpp"
#include "text_ocr.hpp"
#include <future>
#include <SDL3/SDL.h>
#include <optional>

namespace retro {
struct Panel {
    static constexpr int width = 1120, height = 768;
    int extra{};
    bool visible{}, thumb{}, manual{}, tracking = true;
    unsigned cell{}, selection{}, page{}, address{};
    std::optional<unsigned> breakpoint;
    Preview preview;
    int pinned{-1}, pickX{}, pickY{};
    bool pickPending{}, playerOpen{true};
    bool ramOpen{}, manualScan{}, busy{};
    bool textOpen{}, textEditing{}, textValueEdit{}, textSharedEdit{}, textPreview{}, textDirty{};
    TextLab textLab;
    std::string textInput;
    bool textDetails{}, textManual{}, textPickPending{};
    int textPickX{}, textPickY{};
    uint64_t textOcrFrame=UINT64_MAX, textJobFrame=UINT64_MAX, textAccurateFrame=UINT64_MAX;
    bool textJobAccurate{}, textApplied{};
    std::future<std::vector<RecognizedWord>> textJob;
    std::vector<RecognizedWord> textWords;
    std::optional<RecognizedWord> textDetected;
    void reset_text_ocr();
    void poll_text_ocr(const Bus&, bool paused);
    void select_text_at(const Bus&, int x, int y);
    void click_text(int x,int y,Bus&,bool extend);
    bool text_key(SDL_Keycode, Bus&);
    void text_input(const char*);
    void draw_text(SDL_Renderer*, const Bus&, const Coverage&);
    void draw_text_selection(SDL_Renderer*) const;
    void close_text();
    Discovery report;
    Actor tracked;
    unsigned actorIndex{};
    void draw_discovery(SDL_Renderer*, const Bus&);
    RamSearch search;
    unsigned ramPage{};
    std::string ramStatus;
    struct Watch {
        unsigned address{}, width{};
    };
    Watch watch[2]{};
    int axis{};
    void draw_ram(SDL_Renderer*, const Bus&);
    void ram_click(int x, int y, const Bus&);
    PlayerTarget target;
    enum class Source { automatic, rom, sprites };
    Source source = Source::automatic;
    bool gallery{}, zoom{};
    unsigned sprite{}, spriteCount{};
    void reset_preview();
    void switch_source();
    std::string input;
    bool editing{};
    bool key(SDL_Keycode key, const Cpu&, Bus&, Coverage&);
    void click(int x, int y, const Cpu&, const Coverage&, Bus&, bool extend = false);
    void draw(SDL_Renderer*, SDL_Texture*, const Cpu&, const Bus&, const Coverage&, bool paused);
    // A ROM change clears transient selections, not panel preferences.
    void reset_for_rom(bool keep_breakpoint);

  private:
    void draw_processor(SDL_Renderer*, const Cpu&, const Bus&, const Coverage&);
    void update_player_target(const Bus&, std::span<const Video::Sprite>);
    void draw_player(SDL_Renderer*, SDL_Texture*, const Bus&);
    void draw_coverage(SDL_Renderer*, const Bus&, const Coverage&, std::span<const Video::Sprite>);

  public:
    unsigned base(const Cpu& cpu) const {
        return manual ? address : cpu.state.r[15];
    }
    unsigned step(const Cpu& cpu) const {
        return (manual ? thumb : bool(cpu.state.cpsr & 32)) ? 2 : 4;
    }
};
} // namespace retro
