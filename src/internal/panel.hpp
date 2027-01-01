#pragma once
#include "retrolab/discovery.hpp"
#include "retrolab/audio_explorer.hpp"
#include "retrolab/timeline.hpp"
#include "retrolab/text_lab.hpp"
#include "text_ocr.hpp"
#include "retrolab/text_origin.hpp"
#include "retrolab/mod.hpp"
#include "retrolab/mod_resource.hpp"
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
    bool timeOpen{},timeLiveMatches{true};
    std::optional<uint64_t> timeRequest;
    bool timeEditing{},timeInspect{};
    uint32_t timeAddress{ewram_base};
    uint8_t timeWidth{4};
    std::string timeInput,timeWatchStatus;
    std::optional<MemoryChange> timeWatch;
    void draw_time(SDL_Renderer*,const Timeline&);
    void click_time(int x,int y,const Timeline&);
    bool resourceOpen{};
    Video::PixelSource resourcePixel;
    int resourceX{},resourceY{};
    unsigned resourcePart{},resourceByte{},resourceNode{};
    void draw_resource(SDL_Renderer*,const Bus&,const Coverage&);
    void click_resource(int x,int y,const Bus&,const Coverage&);
    uint32_t resource_address() const;
    bool modOpen{},modImportRequested{},modExportRequested{},modPreviewRequested{};
    std::optional<ModSession> modSession;
    std::optional<std::size_t> modTile;
    unsigned modDepth{},modColor{},modColorCount{};
    std::size_t modChanged{};
    bool modSaved{};
    std::array<std::optional<std::size_t>,256> modPalette{};
    std::array<uint16_t,256> modOriginalColors{};
    std::string modStatus;
    void clear_mod_selection();
    void select_mod_resource(const Bus&,const Coverage&);
    void click_mod(int,int,const Bus&,const Coverage&);
    void draw_mod(SDL_Renderer*) const;
    bool mod_key(SDL_Keycode);
    void import_mod(std::span<const uint8_t>,bool raw_tile);
    uint16_t mod_color(unsigned,bool original=false)const;
    bool audioOpen{};
    AudioClip audioClip{};
    std::string audioStatus;
    void draw_audio(SDL_Renderer*, const Bus&);
    bool textOpen{}, textEditing{}, textValueEdit{}, textSharedEdit{}, textPreview{}, textDirty{};
    TextLab textLab;
    std::string textInput;
    bool textDetails{}, textManual{}, textPickPending{};
    int textPickX{}, textPickY{};
    uint64_t textOcrFrame=UINT64_MAX, textJobFrame=UINT64_MAX, textAccurateFrame=UINT64_MAX;
    bool textJobAccurate{}, textApplied{};
    bool textSourceMode=true, sourceVerifyRequested{}, sourceApplyRequested{}, sourceUndoRequested{};
    bool sourceUndoAvailable{};
    uint64_t sourceExpectedCycles{};
    CpuState sourceExpectedCpu{};
    std::vector<TextCandidate> sourceCandidates;
    std::optional<TextCandidate> sourceConfirmed;
    std::optional<RasterTextEvidence> sourceRaster;
    std::vector<DecompressionEvent> sourceDecompressions;
    uint32_t sourceReader{};
    std::future<TextReplayResult> sourceJob;
    std::shared_ptr<std::atomic_bool> sourceCancel;
    std::optional<TextReplayResult> sourcePreview;
    void reset_text_origin();
    void refresh_source_candidates(const Bus&);
    void start_source_preview(const TextHistory&,const Bus&,const CpuState&);
    void poll_source_preview(const Bus&,const CpuState&);
    bool source_pending() const {return sourceVerifyRequested||sourceJob.valid()||sourcePreview.has_value();}
    bool source_current(const Bus& b,const CpuState& c)const{return b.cycles()==sourceExpectedCycles&&c==sourceExpectedCpu;}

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
    void draw(SDL_Renderer*, SDL_Texture*, const Cpu&, const Bus&, const Coverage&, const Timeline&, bool paused);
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
