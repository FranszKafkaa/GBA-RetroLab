#include "internal/panel.hpp"
#include "internal/studio_keys.hpp"
#include "internal/studio_audio.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <filesystem>
#include <chrono>
#include <charconv>
#include <cstdio>
#include <cctype>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <string_view>

namespace {
using namespace retro;
std::mutex requested_rom_mutex;
std::string requested_rom_path,requested_mod_path;
bool mod_dialog_done=false;
void SDLCALL accept_mod_dialog(void*,const char* const* paths,int) {
    std::lock_guard lock(requested_rom_mutex);
    requested_mod_path=paths&&*paths?*paths:"";mod_dialog_done=true;
}
std::vector<uint8_t> read_mod_file(const std::string& path) {
    std::ifstream in(path,std::ios::binary|std::ios::ate);auto size=in.tellg();
    if(size<=0||uint64_t(size)>mod_patch_limit)throw std::runtime_error("Invalid mod file size.");
    std::vector<uint8_t> data(static_cast<std::size_t>(size));in.seekg(0);
    if(!in.read(reinterpret_cast<char*>(data.data()),size))throw std::runtime_error("Cannot read mod file.");
    return data;
}
void export_mod_file(const std::string& path,std::span<const uint8_t> data) {
    auto* f=std::fopen(path.c_str(),"wbx");
    if(!f)throw std::runtime_error("Cannot create a new patch file.");
    auto written=std::fwrite(data.data(),1,data.size(),f);
    if(std::fclose(f)!=0||written!=data.size()) {std::filesystem::remove(path);throw std::runtime_error("Patch write failed.");}
}
void SDLCALL accept_rom_dialog(void*, const char* const* paths, int) {
    if (paths && *paths) {
        std::lock_guard lock(requested_rom_mutex);
        requested_rom_path = *paths;
    }
}
void require(bool ok) {
    if (!ok)
        throw std::runtime_error(SDL_GetError());
}
std::vector<uint8_t> load(const std::string& path) {
    if (path == "--demo")
        return video_demo();
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    auto size = file.tellg();
    if (size < 4 || size > 32 * 1024 * 1024)
        throw std::runtime_error("Invalid ROM or vector file");
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), size))
        throw std::runtime_error("Read failed");
    return bytes;
}
struct Machine {
    Bus bus;
    Cpu cpu;
    Coverage coverage;
    AutoDiscovery detector;
    TextHistory history;
    Timeline timeline;
    struct OriginUndo {
        std::unique_ptr<Bus> bus;
        CpuState cpu, applied;
        uint64_t cycles{};
    };
    std::optional<OriginUndo> originUndo;
    bool stopped{};
    explicit Machine(const std::string& path, const char* vectors):Machine(load(path),vectors) {}
    explicit Machine(std::vector<uint8_t> image,const char* vectors)
        : bus(std::move(image)), cpu(bus), coverage(bus.rom_size()) {
        if (vectors)
            bus.map_vectors(load(vectors));
    }
    bool step_frame(std::optional<unsigned> breakpoint = {}) {
        auto frame = bus.video().frames();
        while (bus.video().frames() == frame) {
            if (!stopped && breakpoint == cpu.state.r[15]) {
                stopped = true;
                return false;
            }
            stopped = false;
            cpu.step();
        }
        return true;
    }
};
using Aspect = Video::Aspect;
constexpr const char* ratios[]{"3:2", "16:10", "16:9"};
using Pixels = std::array<uint32_t, Video::full * Video::height>;
void copy_rgb_frame(const Bus& bus, Pixels& pixels, Aspect aspect) {
    int width = Video::columns(aspect);
    std::array<uint16_t, Video::full> row;
    for (int y = 0; y < Video::height; ++y) {
        bus.video().copy_row(y, aspect, row);
        std::transform(row.begin(), row.begin() + width, pixels.begin() + width * y, rgb888);
    }
}
void copy_rgb_frame(const Machine& m,Pixels& pixels,Aspect aspect) {
    copy_rgb_frame(m.bus,pixels,aspect);
}
void save(Pixels& pixels, const char* path, Aspect aspect) {
    int width = Video::columns(aspect);
    auto* surface = SDL_CreateSurfaceFrom(width, Video::height, SDL_PIXELFORMAT_XRGB8888,
                                          pixels.data(), 4 * width);
    require(surface);
    bool ok = SDL_SavePNG(surface, path);
    SDL_DestroySurface(surface);
    require(ok);
}
int read_gba_buttons() {
    constexpr SDL_Scancode keys[]{SDL_SCANCODE_Z,      SDL_SCANCODE_X,     SDL_SCANCODE_BACKSPACE,
                                  SDL_SCANCODE_RETURN, SDL_SCANCODE_RIGHT, SDL_SCANCODE_LEFT,
                                  SDL_SCANCODE_UP,     SDL_SCANCODE_DOWN,  SDL_SCANCODE_S,
                                  SDL_SCANCODE_A};
    const bool* held = SDL_GetKeyboardState(nullptr);
    int mask = 0;
    for (unsigned i = 0; i < 10; ++i)
        if (held[keys[i]])
            mask |= 1 << i;
    return mask;
}
void studio(std::string path, const char* vectors, bool smoke, bool inspect, bool debug,
            Aspect aspect) {
    require(SDL_Init(SDL_INIT_VIDEO));
    int width = Video::columns(aspect);
    // 160 * 16/9 is fractional. Center the 284 columns at 4x inside the
    // next integral 16:9 window, retaining square pixels on both axes.
    auto window_width = [&] { return aspect == Aspect::wide9 ? 1152 : width * 4; };
    auto window_height = [&] { return aspect == Aspect::wide9 ? 648 : 640; };
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    require(SDL_CreateWindowAndRenderer("RetroLab", window_width(), window_height(),
                                        SDL_WINDOW_RESIZABLE, &window, &renderer));
    SDL_SetWindowMinimumSize(window, width, 160);
    auto* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888,
                                      SDL_TEXTUREACCESS_STREAMING, Video::full, 160);
    require(texture);
    require(SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST));
    auto machine = std::make_unique<Machine>(path, vectors);
    machine->bus.set_pixel_capture(smoke);
    StudioAudio audio(!smoke && !inspect);
    bool muted = false;
    Panel panel;
    std::unique_ptr<Machine> modOriginal;
    std::optional<Panel> modOriginalPanel;
    struct ModImportContext {std::string rom;std::optional<std::size_t> tile;unsigned depth;};
    std::optional<ModImportContext> modImportContext;
    std::string modDialogDirectory;
    auto initialize_discovery_cache = [&] {
        if (smoke || inspect)
            return;
        char* path = SDL_GetPrefPath("RetroLab", "Studio");
        if (path) {
            machine->detector.open(std::filesystem::path(path) / "players", machine->bus);
            SDL_free(path);
        }
    };
    initialize_discovery_cache();
    machine->bus.set_trace(&machine->coverage);
    Pixels pixels{};
    bool paused = false, running = true, step = false;
    bool instruction = false, restart = false;
    auto update_window_layout = [&] {
        panel.extra = 2 * (width - Video::width);
        if (panel.visible) {
            SDL_SetWindowMinimumSize(window, 840, 576);
            SDL_SetWindowSize(window, Panel::width + panel.extra, Panel::height);
        } else {
            panel.editing = false;
            panel.timeOpen = false;
            panel.resourceOpen = false;
            panel.modOpen=false;
            panel.audioOpen = false;
            audio.stop_preview();
            panel.close_text();
            SDL_StopTextInput(window);
            SDL_SetWindowMinimumSize(window, width, 160);
            SDL_SetWindowSize(window, window_width(), window_height());
        }
        require(
            SDL_SetRenderLogicalPresentation(renderer, Panel::width + panel.extra, Panel::height,
                                             panel.visible ? SDL_LOGICAL_PRESENTATION_LETTERBOX
                                                           : SDL_LOGICAL_PRESENTATION_DISABLED));
    };
    auto confirm_quit = [&] {
        const Panel& original=modOriginalPanel?*modOriginalPanel:panel;
        if(!original.modChanged||original.modSaved)return true;
        const SDL_MessageBoxButtonData buttons[]={{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"Keep editing"},{0,1,"Discard unsaved edits"}};
        const SDL_MessageBoxData dialog{SDL_MESSAGEBOX_WARNING,window,"Unsaved RetroMod edits",
            "Export a BPS patch before quitting, or discard the detached changes. The ROM file is unchanged.",2,buttons,nullptr};
        int answer=0;return SDL_ShowMessageBox(&dialog,&answer)&&answer==1;
    };
    auto toggle = [&] {
        panel.visible = !panel.visible;
        if (panel.visible)
            paused = true;
        update_window_layout();
    };
    if (debug)
        toggle();
    int speed = 2;
    constexpr double rates[]{0.25, 0.5, 1, 2, 4};
    constexpr const char* labels[]{"0.25x", "0.5x", "1x", "2x", "4x"};
    std::string status;
    auto deadline = SDL_GetTicksNS();
    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT)
                running = !confirm_quit();
            if (e.type == SDL_EVENT_DROP_FILE && e.drop.data) {
                std::lock_guard lock(requested_rom_mutex);
                requested_rom_path = e.drop.data;
            }
            if (panel.visible && e.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                e.button.button == SDL_BUTTON_LEFT) {
                require(SDL_ConvertEventToRenderCoordinates(renderer, &e));
                bool editing_before=panel.textEditing;
                if(panel.timeOpen) panel.click_time(int(e.button.x),int(e.button.y),machine->timeline);
                else panel.click(int(e.button.x), int(e.button.y), machine->cpu, machine->coverage,
                            machine->bus, SDL_GetModState() & SDL_KMOD_SHIFT);
                if (!editing_before && panel.textEditing) SDL_StartTextInput(window);
                if (editing_before && !panel.textEditing) SDL_StopTextInput(window);
                paused = true;
            }
            if (e.type == SDL_EVENT_TEXT_INPUT && panel.textEditing) {
                panel.text_input(e.text.text);
                continue;
            }
            if (e.type != SDL_EVENT_KEY_DOWN || e.key.repeat)
                continue;
            if (panel.textEditing || (panel.textOpen && (!panel.textLab.pending.empty() || panel.source_pending()))) {
                bool editing = panel.textEditing;
                panel.text_key(e.key.key, machine->bus);
                if (editing && !panel.textEditing)
                    SDL_StopTextInput(window);
                continue;
            }
            // Shift+M returns from the detached play session, or opens the editor.
            if(e.key.key==SDLK_M && (e.key.mod&SDL_KMOD_SHIFT) && !panel.editing) {
                if(modOriginal) {
                    audio.reset(machine->bus);machine=std::move(modOriginal);
                    panel=std::move(*modOriginalPanel);modOriginalPanel.reset();
                    machine->bus.set_trace(panel.tracking?&machine->coverage:nullptr);
                    panel.visible=true;panel.modOpen=true;
                    paused=true;step=instruction=false;update_window_layout();
                    copy_rgb_frame(*machine,pixels,aspect);status="Original paused game restored.";
                    continue;
                }
                if(!panel.visible)toggle();
                if(panel.modOpen){panel.modOpen=false;panel.resourceOpen=true;continue;}
                try {
                    auto live=machine->bus.text_region(rom_base);
                    if(!panel.modSession) {
                        auto original=load(path);
                        if(!std::equal(live.begin(),live.end(),original.begin(),original.end()))
                            throw std::runtime_error("Live ROM differs from original file; restart before opening RetroMod.");
                        panel.modSession.emplace(std::move(original));panel.modChanged=0;panel.modSaved=false;
                    } else if(!std::equal(live.begin(),live.end(),panel.modSession->original().begin(),panel.modSession->original().end()))
                        throw std::runtime_error("Live ROM differs from RetroMod base; restart before selecting resources.");
                    panel.close_text();panel.resourceOpen=panel.audioOpen=panel.timeOpen=false;audio.stop_preview();
                    panel.modOpen=true;paused=true;
                    if(!machine->bus.video().has_source_frame())step=true;
                    panel.select_mod_resource(machine->bus,machine->coverage);
                } catch(const std::exception& ex){status=ex.what();}
                continue;
            }
            if(modOriginal && (e.key.key==SDLK_O||(e.key.key==SDLK_R&&!(e.key.mod&SDL_KMOD_SHIFT)))) {status="Shift+M returns to original before opening/restarting.";continue;}
            if(panel.modOpen) {
                if(panel.mod_key(e.key.key)){paused=true;continue;}
                if(e.key.key==SDLK_D||e.key.key==SDLK_T||
                   (e.key.mod&SDL_KMOD_SHIFT&&(e.key.key==SDLK_A||e.key.key==SDLK_B||e.key.key==SDLK_R)))panel.modOpen=false;
            }
            if(e.key.key==SDLK_B && (e.key.mod&SDL_KMOD_SHIFT) && !panel.editing) {
                if(!panel.visible) toggle();
                panel.close_text();panel.resourceOpen=panel.audioOpen=false;audio.stop_preview();
                panel.timeOpen=!panel.timeOpen;panel.timeEditing=false;panel.timeRequest.reset();paused=true;
                if(machine->timeline.empty())machine->timeline.sync(machine->bus,machine->cpu.state);
                continue;
            }
            if(panel.timeOpen) {
                if(panel.timeEditing) {
                    if(e.key.key==SDLK_ESCAPE)panel.timeEditing=false;
                    else if(e.key.key==SDLK_BACKSPACE&&!panel.timeInput.empty())panel.timeInput.pop_back();
                    else if(e.key.key==SDLK_RETURN) {
                        uint32_t next=0;
                        auto [end,error]=std::from_chars(panel.timeInput.data(),panel.timeInput.data()+panel.timeInput.size(),next,16);
                        if(error==std::errc{}&&end==panel.timeInput.data()+panel.timeInput.size()) {
                            panel.timeAddress=next;panel.timeInspect=true;
                        } else panel.timeWatchStatus="Invalid hexadecimal address.";
                        panel.timeEditing=false;
                    } else if(panel.timeInput.size()<8&&((e.key.key>='0'&&e.key.key<='9')||
                              (e.key.key>='a'&&e.key.key<='f')))panel.timeInput+=char(e.key.key);
                    continue;
                }
                if(e.key.key==SDLK_G){panel.timeEditing=true;panel.timeInput.clear();paused=true;continue;}
                if(e.key.key==SDLK_V){panel.timeWidth=panel.timeWidth==4?1:panel.timeWidth*2;panel.timeWatch.reset();continue;}
                if(e.key.key==SDLK_M){panel.timeInspect=true;paused=true;continue;}
                const auto& history=machine->timeline;
                auto frame=history.current();
                if(e.key.key==SDLK_LEFTBRACKET || e.key.key==SDLK_COMMA) {
                    auto delta=e.key.key==SDLK_COMMA?30u:1u;
                    panel.timeRequest=frame-history.first()<delta?history.first():frame-delta;
                    paused=true;continue;
                }
                if(e.key.key==SDLK_RIGHTBRACKET || e.key.key==SDLK_PERIOD) {
                    panel.timeRequest=std::min(history.last(),frame+(e.key.key==SDLK_PERIOD?30u:1u));
                    paused=true;continue;
                }
                if(e.key.key==SDLK_HOME || e.key.key==SDLK_END) {
                    panel.timeRequest=e.key.key==SDLK_HOME?history.first():history.last();
                    paused=true;continue;
                }
                if(e.key.key==SDLK_D || e.key.key==SDLK_T ||
                   (e.key.mod&SDL_KMOD_SHIFT && (e.key.key==SDLK_A || e.key.key==SDLK_R)))
                    panel.timeOpen=false;
            }
            if(e.key.key==SDLK_A && (e.key.mod&SDL_KMOD_SHIFT) && !panel.editing) {
                if(!panel.visible) toggle();
                panel.close_text();
                panel.resourceOpen=false;
                panel.audioOpen=!panel.audioOpen;
                if(panel.audioOpen) panel.audioClip.discontinuity();
                paused=true;
                audio.stop_preview();
                panel.audioStatus=panel.audioOpen?"Space: collect live stereo audio.":"";
                continue;
            }
            if(panel.audioOpen) {
                if(e.key.key==SDLK_P || e.key.key==SDLK_J) {
                    paused=true;
                    if(e.key.key==SDLK_P && audio.previewing()) {
                        audio.stop_preview();panel.audioStatus="Preview stopped.";continue;
                    }
                    audio.update(machine->bus,false);
                    const auto clip=panel.audioClip.samples();
                    panel.audioStatus=audio.preview(clip,e.key.key==SDLK_J)?(e.key.key==SDLK_J?"Looping captured clip.":"Playing captured clip."):"No clip or audio device.";
                    continue;
                }
                if(e.key.key==SDLK_C) {
                    audio.stop_preview();panel.audioClip.discontinuity();
                    panel.audioStatus="Capture cleared.";continue;
                }
                if(e.key.key==SDLK_V) {
                    if(!panel.audioClip.size()){panel.audioStatus="Capture audio before exporting.";continue;}
                    auto stamp=std::chrono::system_clock::now().time_since_epoch().count();
                    auto filename="retrolab-audio-"+std::to_string(stamp)+".wav";
                    auto bytes=panel.audioClip.wav();
                    std::ofstream out(filename,std::ios::binary);
                    out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
                    out.close();
                    panel.audioStatus=out?"Saved "+filename:"Export failed.";
                    continue;
                }
                if(e.key.key==SDLK_D || e.key.key==SDLK_T) {
                    panel.audioOpen=false;audio.stop_preview();
                }
            }
            if(e.key.key==SDLK_R && (e.key.mod&SDL_KMOD_SHIFT) && !panel.editing) {
                if(!panel.visible) toggle();
                panel.close_text();panel.audioOpen=false;audio.stop_preview();
                panel.resourceOpen=!panel.resourceOpen;panel.resourcePixel={};
                paused=true;
                if(panel.resourceOpen&&!machine->bus.video().has_source_frame()) step=true;
                continue;
            }
            if(panel.resourceOpen || panel.modOpen) {
                if(e.key.key==studio_keys::trace) {
                    panel.key(e.key.key,machine->cpu,machine->bus,machine->coverage);continue;
                }
                if(!panel.modOpen&&e.key.key==SDLK_J) {
                    panel.resourceByte^=1;panel.resourceNode=0;continue;
                }
                if(e.key.key==SDLK_D || e.key.key==SDLK_T) panel.resourceOpen=false;
            }
            if (e.key.key == SDLK_T && !(e.key.mod & SDL_KMOD_SHIFT) && !panel.editing) {
                if (!panel.visible)
                    toggle();
                if (panel.textOpen)
                    panel.close_text();
                else {
                    panel.textOpen = true;
                    panel.reset_text_ocr();
                    panel.textLab.focus = {};
                    panel.textLab.cells.clear();
                    panel.textLab.length = 1;
                    panel.textLab.status = "Click a word to find the original string; B selects visual tools.";
                    if (!machine->bus.video().has_source_frame())
                        step = true; // capture one complete frame, then pause
                    paused = true;
                }
                continue;
            }
            if (panel.textOpen && panel.text_key(e.key.key, machine->bus)) {
                paused = true;
                if (panel.textEditing)
                    SDL_StartTextInput(window);
                continue;
            }
            if (e.key.key == SDLK_W) {
                aspect = Aspect((unsigned(aspect) + 1) % 3);
                width = Video::columns(aspect);
                copy_rgb_frame(*machine, pixels, aspect);
                update_window_layout();
                continue;
            }
            if (e.key.key == studio_keys::player_ram && panel.textOpen)
                panel.close_text();
            if (e.key.key == studio_keys::player_ram && !panel.visible) {
                toggle();
                panel.ramOpen = panel.playerOpen = true;
                continue;
            }
            if (e.key.key == SDLK_Y) {
                muted = !muted;
                continue;
            }
            if (e.key.key == SDLK_F && !panel.editing) {
                audio.toggle_filter();
                continue;
            }
            if (e.key.key == SDLK_I) {
                toggle();
                continue;
            }
            if (panel.visible && !panel.audioOpen && !panel.resourceOpen && !panel.timeOpen && !panel.modOpen &&
                panel.key(e.key.key, machine->cpu, machine->bus, machine->coverage))
                continue;
            switch (e.key.key) {
            case studio_keys::step_instruction:
                if (!panel.visible)
                    toggle();
                paused = instruction = true;
                break;
            case SDLK_R:
                if (panel.visible)
                    restart = true;
                break;
            case SDLK_ESCAPE:
                if(panel.modOpen){panel.modOpen=false;panel.resourceOpen=true;}
                else running = !confirm_quit();
                break;
            case SDLK_SPACE:
                audio.stop_preview();
                paused = !paused;
                break;
            case SDLK_N:
                audio.stop_preview();
                paused = step = true;
                break;
            case SDLK_MINUS:
                speed = std::max(0, speed - 1);
                break;
            case SDLK_EQUALS:
            case SDLK_PLUS:
                speed = std::min(4, speed + 1);
                break;
            case SDLK_O: {
                static const SDL_DialogFileFilter filters[] = {{"GBA", "gba;bin"}, {"All", "*"}};
                paused = true;
                SDL_ShowOpenFileDialog(accept_rom_dialog, nullptr, window, filters, 2, nullptr,
                                       false);
                break;
            }
            case studio_keys::capture_png:
                try {
                    auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
                    status = "retrolab-" + std::to_string(stamp) + ".png";
                    save(pixels, status.c_str(), aspect);
                } catch (const std::exception& err) {
                    status = err.what();
                    if(panel.modOpen)panel.modStatus=status;
                }
                break;
            }
        }
        if (!running)
            break;
        std::string next,modInput;bool modDialogDone=false;
        {
            std::lock_guard lock(requested_rom_mutex);
            next.swap(requested_rom_path);modInput.swap(requested_mod_path);modDialogDone=mod_dialog_done;mod_dialog_done=false;
        }
        try {
            try {
            if(panel.modImportRequested) {
                panel.modImportRequested=false;
                if(modImportContext)panel.modStatus="A mod file dialog is already open.";
                else {
                    modImportContext=ModImportContext{path,panel.modTile,panel.modDepth};
                    static const SDL_DialogFileFilter filters[]={{"Mod patch / raw tile","bps;ips;bin;4bpp;8bpp"},{"All files","*"}};
                    auto local=std::filesystem::current_path()/"mods";
                    modDialogDirectory=std::filesystem::is_directory(local)?local.string():"";
                    SDL_ShowOpenFileDialog(accept_mod_dialog,nullptr,window,filters,2,modDialogDirectory.empty()?nullptr:modDialogDirectory.c_str(),false);
                }
            }
            if(modDialogDone) {
                auto context=modImportContext;modImportContext.reset();
                if(!modInput.empty()&&panel.modOpen) {
                auto bytes=read_mod_file(modInput);auto ext=std::filesystem::path(modInput).extension().string();
                std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return char(std::tolower(c));});
                bool tile=ext==".bin"||ext==".4bpp"||ext==".8bpp";
                if(!context||context->rom!=path||
                   (tile&&(context->tile!=panel.modTile||context->depth!=panel.modDepth)))
                    throw std::runtime_error("Import selection changed; choose the file again.");
                if((ext==".4bpp"&&panel.modDepth!=4)||(ext==".8bpp"&&panel.modDepth!=8))
                    throw std::runtime_error("Imported tile bit depth differs from selection.");
                panel.import_mod(bytes,tile);
                }
            }
            if(panel.modExportRequested) {
                panel.modExportRequested=false;
                if(!panel.modChanged)panel.modStatus="Edit or import a patch first.";
                else {
                    auto stamp=std::chrono::system_clock::now().time_since_epoch().count();
                    auto filename="retrolab-mod-"+std::to_string(stamp)+".bps";
                    export_mod_file(filename,panel.modSession->export_patch(PatchFormat::bps));
                    panel.modSaved=true;panel.modStatus="Exported "+filename;
                }
            }
            if(panel.modPreviewRequested) {
                panel.modPreviewRequested=false;
                if(!panel.modChanged)panel.modStatus="No edited bytes to preview.";
                else {
                    auto image=panel.modSession->image();
                    auto preview=std::make_unique<Machine>(std::vector<uint8_t>(image.begin(),image.end()),vectors);
                    audio.reset(machine->bus);modOriginal=std::move(machine);machine=std::move(preview);
                    machine->bus.set_trace(panel.tracking?&machine->coverage:nullptr);
                    bool trace=panel.tracking;
                    modOriginalPanel.emplace(std::move(panel));panel=Panel{};panel.tracking=trace;panel.visible=false;
                    paused=false;step=instruction=false;update_window_layout();pixels.fill(0);
                    status="MOD PREVIEW: Shift+M restores original game.";
                }
            }
            } catch(const std::exception& err) {
                panel.modStatus=err.what();status=panel.modStatus;
            }
            if(modOriginal){restart=false;if(!next.empty()){next.clear();status="Shift+M restores original before opening another ROM.";}}
            if (restart)
                next = path;
            if (!next.empty()) {
                if(next!=path&&panel.modChanged&&!panel.modSaved) {status="Export or reset RetroMod before opening another ROM.";next.clear();}
            }
            if (!next.empty()) {
                auto replacement=std::make_unique<Machine>(next,vectors);
                if(next!=path){panel.modSession.reset();panel.modChanged=0;panel.modSaved=false;modImportContext.reset();}
                machine=std::move(replacement);
                machine->bus.set_pixel_capture(smoke || panel.textOpen || panel.resourceOpen || panel.modOpen);
                SDL_StopTextInput(window);
                audio.reset(machine->bus);
                initialize_discovery_cache();
                panel.reset_for_rom(restart);
                if (panel.tracking)
                    machine->bus.set_trace(&machine->coverage);
                path = next;
                paused = restart || panel.visible;
                status.clear();
                pixels.fill(0);
            }
            if(panel.timeRequest) {
                auto requested=*panel.timeRequest;panel.timeRequest.reset();
                paused=true;instruction=step=false;
                if(auto restored=machine->timeline.seek(requested)) {
                    audio.reset(machine->bus);
                    machine->bus=std::move(*restored->bus);
                    machine->cpu.state=restored->cpu;
                    machine->stopped=false;
                    machine->originUndo.reset();
                    machine->history.clear();
                    machine->coverage=Coverage(machine->bus.rom_size());
                    machine->bus.set_trace(panel.tracking?&machine->coverage:nullptr);
                    machine->detector=AutoDiscovery{};
                    initialize_discovery_cache();
                    panel.reset_for_rom(true);
                    panel.timeOpen=true;
                    copy_rgb_frame(*machine,pixels,aspect);
                    status="Verified frame "+std::to_string(requested);
                } else status=machine->timeline.status();
            }
            if(panel.timeInspect) {
                panel.timeInspect=false;
                panel.timeWatch=machine->timeline.inspect(panel.timeAddress,panel.timeWidth,machine->timeline.current());
                panel.timeWatchStatus=panel.timeWatch?"Previous-frame write replay verified.":"No previous frame, or invalid/unmapped address.";
            }
            // Source preview works on detached machines. Only explicit
            // Apply replaces the paused machine with the verified replay.
            if (panel.textOpen) {
                auto reset_debugger=[&] {
                    machine->history.clear();
                    machine->timeline.clear();
                    machine->stopped=false;
                    machine->coverage=Coverage(machine->bus.rom_size());
                    machine->bus.set_trace(panel.tracking?&machine->coverage:nullptr);
                    machine->detector.result={};
                    panel.report={};
                    panel.search={};
                    panel.tracked={};
                    panel.textLab.pending.clear(); panel.textLab.undo.clear();
                    panel.textLab.focus={}; panel.textLab.cells.clear(); panel.textLab.word_bounds.reset();
                    audio.reset(machine->bus);
                    panel.textPreview=false;
                    panel.textDirty=true;
                };
                if(panel.sourceVerifyRequested)
                    panel.start_source_preview(machine->history,machine->bus,machine->cpu.state);
                panel.poll_source_preview(machine->bus,machine->cpu.state);
                if(panel.sourceApplyRequested) {
                    panel.sourceApplyRequested=false;
                    if(panel.sourcePreview && panel.source_current(machine->bus,machine->cpu.state)) {
                        auto saved=std::make_unique<Bus>(machine->bus);
                        saved->set_trace(nullptr);
                        auto old_cpu=machine->cpu.state;
                        machine->bus=std::move(*panel.sourcePreview->preview);
                        machine->cpu.state=panel.sourcePreview->cpu;
                        machine->originUndo=Machine::OriginUndo{std::move(saved),old_cpu,
                            machine->cpu.state,machine->bus.cycles()};
                        reset_debugger();
                        panel.sourcePreview.reset();
                        panel.textApplied=true;
                        panel.textLab.status="Verified original string applied. U restores the paused state.";
                    } else {
                        panel.sourcePreview.reset();
                        panel.textLab.status="Source preview stale; not applied.";
                        panel.textDirty=true;
                    }
                }
                if(panel.sourceUndoRequested) {
                    panel.sourceUndoRequested=false;
                    if(machine->originUndo && machine->bus.cycles()==machine->originUndo->cycles &&
                       machine->cpu.state==machine->originUndo->applied) {
                        machine->bus=std::move(*machine->originUndo->bus);
                        machine->cpu.state=machine->originUndo->cpu;
                        machine->originUndo.reset();
                        reset_debugger();
                        panel.textApplied=false;
                        panel.textInput.clear();
                        panel.sourceConfirmed.reset();
                        panel.sourceReader=0;
                        panel.textLab.status="Undo restored original game state.";
                    } else panel.textLab.status="Game advanced; source undo is unavailable.";
                }
                panel.sourceUndoAvailable=machine->originUndo.has_value();
            }
            // Pay the per-pixel provenance cost only while Text Lab is open.
            machine->bus.set_pixel_capture(smoke || panel.textOpen || panel.resourceOpen || panel.modOpen);
            audio.update(machine->bus, !paused && !muted && speed == 2 && !step && !instruction);
            if(panel.audioOpen) {
                if(!machine->bus.pcm_capture()) machine->bus.set_pcm_capture(true);
                if(!machine->bus.direct_sound_capture()) machine->bus.set_direct_sound_capture(true);
            } else {
                if(!audio.active() && machine->bus.pcm_capture()) machine->bus.set_pcm_capture(false);
                if(machine->bus.direct_sound_capture()) machine->bus.set_direct_sound_capture(false);
            }
            if (!paused || step || instruction) {
                panel.resourcePixel={};panel.clear_mod_selection();
                panel.timeWatch.reset();panel.timeWatchStatus.clear();
                auto keys=uint16_t(read_gba_buttons());
                machine->originUndo.reset();
                panel.sourceUndoAvailable=false;
                if(panel.textOpen){
                    panel.sourceCandidates.clear();panel.sourceConfirmed.reset();panel.sourceRaster.reset();panel.sourceReader=0;
                    panel.textDetected.reset();panel.textPickPending=false;panel.textApplied=false;
                    panel.textLab.focus={};panel.textLab.cells.clear();panel.textLab.word_bounds.reset();
                }
                if(instruction) {machine->history.clear();}
                else {
                    machine->timeline.sync(machine->bus,machine->cpu.state);
                    if(!smoke && !inspect) machine->history.remember(machine->bus,machine->cpu.state,keys);
                }
                machine->bus.set_keys(keys);
                if (instruction) {
                    machine->stopped = false;
                    machine->cpu.step();
                    panel.manual = false;
                } else if (!machine->step_frame(panel.breakpoint)) {
                    machine->history.clear();
                    paused = true;
                    panel.manual = false;
                    if (!panel.visible)
                        toggle();
                } else machine->timeline.record(machine->bus,machine->cpu.state,keys);
                panel.textPreview = false;
                panel.textDirty = false;
                copy_rgb_frame(*machine, pixels, aspect);
            } else if (panel.textDirty) {
                copy_rgb_frame(*machine, pixels, aspect);
                if(panel.textOpen && panel.sourcePreview) {
                    copy_rgb_frame(*panel.sourcePreview->preview,pixels,aspect);
                } else if (panel.textOpen && panel.textPreview) {
                    if(panel.textLab.pending.empty()) {
                        machine->history.clear();machine->timeline.clear();machine->originUndo.reset();
                        panel.sourceUndoAvailable=false;
                    }
                    // Clone only for preview; the actual Bus is patched only by explicit confirmation.
                    auto scratch = std::make_unique<Bus>(machine->bus);
                    scratch->set_trace(nullptr);
                    scratch->set_pixel_capture(false);
                    for (auto p : panel.textLab.pending)
                        scratch->patch_video_halfword(p.address, p.after);
                    auto frame = scratch->video().preview_frame();
                    for (int y = 0; y < Video::height; ++y)
                        for (int x = 0; x < Video::width; ++x)
                            pixels[y * width + (width - Video::width) / 2 + x] =
                                rgb888(frame[y * Video::width + x]);
                }
                panel.textDirty = false;
            }
        } catch (const std::exception& err) {
            machine->history.clear();
            machine->timeline.clear();
            if (smoke)
                throw;
            paused = true;
            status = err.what();
            if(panel.modOpen)panel.modStatus=status;
        }
        // Breakpoints, exceptions, ROM changes, pause and non-native speed
        // must never leave queued sound from a previous emulated state.
        if(panel.audioOpen) {
            if(machine->bus.dropped_pcm_frames() || machine->bus.dropped_direct_sound_events()) {
                panel.audioClip.discontinuity();
                panel.audioStatus="Capture gap; restarted the clip.";
            } else {
                panel.audioClip.append(machine->bus.pcm_frames());
                panel.audioClip.observe(machine->bus.direct_sound_events());
            }
            machine->bus.clear_direct_sound_events();
            if(!audio.active()) machine->bus.clear_pcm_frames();
        }
        audio.update(machine->bus, !paused && !muted && speed == 2);
        audio.submit(machine->bus);
        audio.tick_preview();
        if (panel.textOpen && !smoke && !inspect) {
            auto events=machine->coverage.decompressions();
            panel.sourceDecompressions.assign(events.begin(),events.end());
            panel.poll_text_ocr(machine->bus,paused);
        }
        bool refresh = paused && panel.visible && !panel.textOpen && !panel.audioOpen && !panel.resourceOpen && !panel.timeOpen && !panel.modOpen && panel.ramOpen && !panel.manualScan;
        machine->detector.update(machine->bus, machine->cpu.state,
                                 !inspect && !smoke && (!paused || refresh), refresh);
        panel.busy = machine->detector.running();
        if(panel.timeOpen) panel.timeLiveMatches=!machine->timeline.empty()&&
            machine_hash(machine->bus,machine->cpu.state)==machine->timeline.current_hash();
        if (panel.visible)
            panel.report = machine->detector.result;
        restart = instruction = step = false;
        std::string title =
            "RetroLab   |   " +
            (path == "--demo" ? "Sunset" : std::filesystem::path(path).filename().string());
        title += "   |   " + std::string(paused ? "Paused" : labels[speed]) + "   #" +
                 std::to_string(machine->bus.video().frames());
        title += "   |   W " + std::string(ratios[unsigned(aspect)]);
        title += "   |   Y Audio " + std::string(!audio.available() ? "unavailable" : muted ? "muted" : audio.buffering() ? "buffering" : audio.active() ? "on" : "paused");
        title += "   F " + std::string(audio.filter_name());
        if (audio.underruns())
            title += " (underruns: " + std::to_string(audio.underruns()) + ")";
        title += "   |   " + (status.empty()
                                  ? "T Text   Shift+A Audio   Shift+R Resources   Shift+B Time   I Debug   O Open   Space Pause   N Step   +/- Speed   K PNG"
                                  : status);
        SDL_SetWindowTitle(window, title.c_str());
        int w, h;
        require(SDL_GetRenderOutputSize(renderer, &w, &h));
        int k = std::max(1, std::min(w / width, h / 160));
        SDL_FRect rect{float((w - width * k) / 2), float((h - 160 * k) / 2), float(width * k),
                       float(160 * k)};
        SDL_Rect update{0, 0, width, 160};
        SDL_FRect src{0, 0, float(width), 160};
        require(SDL_UpdateTexture(texture, &update, pixels.data(), 4 * width));
        SDL_SetRenderDrawColor(renderer, 13, 15, 22, 255);
        require(SDL_RenderClear(renderer));
        if (panel.visible)
            panel.draw(renderer, texture, machine->cpu, machine->bus, machine->coverage, machine->timeline, paused);
        else
            require(SDL_RenderTexture(renderer, texture, &src, &rect));
        if (inspect && panel.visible && panel.cell == 2) {
            auto matches = machine->coverage.matches(2);
            if (matches.size() != 1 ||
                machine->coverage.row(matches.front()).destination != vram_base)
                throw std::runtime_error("Expected DMA association");
            auto* surface = SDL_RenderReadPixels(renderer, nullptr);
            require(surface);
            bool ok = SDL_SavePNG(surface, "debugger.png");
            SDL_DestroySurface(surface);
            require(ok);
            // The demo loops at the current PC. Stop before it, then resume once.
            auto count = machine->cpu.state.instructions;
            panel.click(50, 540, machine->cpu, machine->coverage, machine->bus);
            if (!panel.breakpoint || machine->step_frame(panel.breakpoint) ||
                machine->cpu.state.instructions != count || machine->step_frame(panel.breakpoint) ||
                machine->cpu.state.instructions != count + 1)
                throw std::runtime_error("Breakpoint or resume failed");
            break;
        }
        require(SDL_RenderPresent(renderer));
        if (inspect && machine->bus.video().frames() >= 2) {
            if (!panel.visible) {
                SDL_Event key{};
                key.type = SDL_EVENT_KEY_DOWN;
                key.key.key = SDLK_I;
                require(SDL_PushEvent(&key));
                continue;
            }
            SDL_Event click{};
            click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            click.button.button = SDL_BUTTON_LEFT;
            click.button.x = 570 + panel.extra;
            click.button.y = 110;
            require(SDL_PushEvent(&click));
        }
        if (smoke) {
            static unsigned iteration = 0;
            static uint64_t beforeInstruction = 0, beforeTextCycles = 0;
            static uint32_t textAddress = 0;
            static uint64_t originalModHash=0;
            static std::size_t testModOffset=0;
            static uint16_t oldTextValue = 0, newTextValue = 0;
            ++iteration;
            auto key_event = [](SDL_Keycode code, SDL_Keymod mod = SDL_KMOD_NONE) {
                SDL_Event key{};
                key.type = SDL_EVENT_KEY_DOWN;
                key.key.key = code;
                key.key.mod = mod;
                require(SDL_PushEvent(&key));
            };
            if (iteration == 2 &&
                (!paused || !panel.visible || !panel.ramOpen || machine->bus.video().frames() != 1))
                throw std::runtime_error("Pause failed");
            if (iteration == 3) {
                if (!paused || panel.visible || machine->bus.video().frames() != 2 || speed != 3)
                    throw std::runtime_error("Step or speed control failed");
            }
            if (iteration >= 4 && iteration <= 6) {
                if (width != (iteration == 4   ? 256
                              : iteration == 5 ? 284
                                               : 240) ||
                    machine->bus.video().frames() != 2)
                    throw std::runtime_error("Widescreen switch failed");
                if (iteration == 5 && (w * 9 != h * 16 || rect.w != 284 * k || rect.h != 160 * k))
                    throw std::runtime_error("Non-square widescreen pixels");
                if (iteration == 6) {
                    beforeInstruction = machine->cpu.state.instructions;
                    SDL_Event key{};
                    key.type = SDL_EVENT_KEY_DOWN;
                    key.key.key = SDLK_E;
                    require(SDL_PushEvent(&key));
                    key.key.key = SDLK_H;
                    require(SDL_PushEvent(&key));
                    key.key.key = SDLK_K;
                    require(SDL_PushEvent(&key));
                    continue;
                }
            }
            if (iteration == 7) {
                if (!paused || !panel.visible || panel.tracking ||
                    machine->cpu.state.instructions != beforeInstruction + 1 ||
                    !status.starts_with("retrolab-") || !std::filesystem::exists(status))
                    throw std::runtime_error("Mac-friendly shortcuts failed");
                std::filesystem::remove(status); // only the PNG created by this smoke run
                key_event(SDLK_T);
                continue;
            }
            if (iteration == 8) {
                if (!paused || !panel.visible || !panel.textOpen || !panel.textSourceMode)
                    throw std::runtime_error("T did not open original string mode");
                panel.textSourceMode=false; // exercise the separate visual editor
                SDL_Event click{};
                click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                click.button.button = SDL_BUTTON_LEFT;
                click.button.x = 64;
                click.button.y = 88;
                require(SDL_PushEvent(&click));
                continue;
            }
            if (iteration == 9) {
                auto source = panel.textLab.focus;
                if (!source.valid() || source.kind != Video::PixelKind::bitmap || source.bpp != 16)
                    throw std::runtime_error("Text Lab did not identify the bitmap pixel");
                textAddress = source.pixel;
                oldTextValue = machine->bus.peek(textAddress, 2);
                newTextValue = oldTextValue == 0x7c00 ? 0x001f : 0x7c00;
                beforeTextCycles = machine->bus.cycles();
                key_event(SDLK_V);
                SDL_Event input{};
                input.type = SDL_EVENT_TEXT_INPUT;
                input.text.text = newTextValue == 0x7c00 ? "7C00" : "001F";
                require(SDL_PushEvent(&input));
                key_event(SDLK_RETURN);
                continue;
            }
            if (iteration == 10) {
                if (panel.textLab.pending.empty() || !panel.textPreview ||
                    machine->bus.peek(textAddress, 2) != oldTextValue ||
                    machine->bus.cycles() != beforeTextCycles)
                    throw std::runtime_error("Text Lab preview modified the actual machine");
                key_event(SDLK_RETURN);
                continue;
            }
            if (iteration == 11) {
                if (!panel.textLab.pending.empty() || machine->bus.peek(textAddress, 2) != newTextValue ||
                    machine->bus.cycles() != beforeTextCycles)
                    throw std::runtime_error("Text Lab did not apply the preview");
                key_event(SDLK_U);
                continue;
            }
            if (iteration == 12) {
                if (machine->bus.peek(textAddress, 2) != oldTextValue ||
                    machine->bus.cycles() != beforeTextCycles)
                    throw std::runtime_error("Text Lab undo failed");
                key_event(SDLK_T, SDL_KMOD_SHIFT);
                continue;
            }
            if (iteration == 13) {
                if (!panel.textOpen || !panel.manual)
                    throw std::runtime_error("Shift+T did not preserve ARM/Thumb selection");
                // The platform-specific recognizer is separately tested on an
                // original image. Here use a fixture result to exercise the real UI.
                panel.textOcrFrame=panel.textAccurateFrame=machine->bus.video().frames();
                panel.textWords={{"START",{16,16,48,30},1}};
                panel.click_text(24+2*25,48+2*22,machine->bus,false);
                if(!panel.textDetected || panel.textDetected->text!="START" || !panel.textLab.word_bounds)
                    throw std::runtime_error("Word click did not select the full rectangle");
                panel.click_text(552,246,machine->bus,false);
                if(!panel.textEditing) throw std::runtime_error("Edit button did not open replacement");
                panel.text_input("STOP");
                panel.click_text(552,246,machine->bus,false);
                if(panel.textLab.pending.empty()) throw std::runtime_error("Word preview button failed");
                panel.click_text(552,246,machine->bus,false);
                if(!panel.textApplied || !panel.textLab.pending.empty()) throw std::runtime_error("Word apply button failed");
                panel.click_text(730,246,machine->bus,false);
                if(panel.textApplied) throw std::runtime_error("Word undo button failed");
                panel.click_text(560,300,machine->bus,false);
                if(!panel.textDetails) throw std::runtime_error("Memory details button failed");
                key_event(SDLK_T);
                continue;
            }
            if (iteration == 14) {
                if (panel.textOpen)
                    throw std::runtime_error("T did not close Text Lab");
                key_event(SDLK_T);
                continue;
            }
            if (iteration == 15) {
                if(!panel.textOpen||!panel.textSourceMode) throw std::runtime_error("Source mode not default");
                // Core and OCR verification have independent tests. Inject a
                // verified fixture state to exercise the real apply/undo path.
                TextReplayResult proof;
                proof.preview=std::make_unique<Bus>(machine->bus);
                proof.cpu=machine->cpu.state;
                textAddress=ewram_base+0x100;
                oldTextValue=machine->bus.peek(textAddress,1);
                newTextValue=oldTextValue^255;
                proof.preview->patch_ram(textAddress,1,newTextValue);
                panel.sourceExpectedCycles=machine->bus.cycles();
                panel.sourceExpectedCpu=machine->cpu.state;
                panel.sourcePreview=std::move(proof);
                panel.click_text(552,246,machine->bus,false);
                continue;
            }
            if(iteration==16) {
                if(!panel.textApplied||machine->bus.peek(textAddress,1)!=newTextValue)
                    throw std::runtime_error("Verified source apply failed");
                key_event(SDLK_U);continue;
            }
            if(iteration==17) {
                if(panel.textApplied||machine->bus.peek(textAddress,1)!=oldTextValue)
                    throw std::runtime_error("Verified source undo failed");
                key_event(SDLK_T);continue;
            }
            if(iteration==18) {
                if(panel.textOpen)throw std::runtime_error("Source panel close failed");
                key_event(SDLK_A,SDL_KMOD_SHIFT);key_event(SDLK_N);continue;
            }
            if(iteration==19) {
                if(!panel.audioOpen||!panel.audioClip.size()) throw std::runtime_error("Audio Lab capture failed");
                key_event(SDLK_C);continue;
            }
            if(iteration==20) {
                if(panel.audioClip.size()) throw std::runtime_error("Audio Lab clear failed");
                key_event(SDLK_A,SDL_KMOD_SHIFT);continue;
            }
            if(iteration==21) {
                if(panel.audioOpen) throw std::runtime_error("Audio Lab close failed");
                key_event(SDLK_H);key_event(SDLK_R);continue;
            }
            if(iteration==22) {
                if(!panel.tracking) throw std::runtime_error("Trace must be enabled");
                key_event(SDLK_R,SDL_KMOD_SHIFT);key_event(SDLK_N);continue;
            }
            if(iteration==23) {
                if(!panel.resourceOpen) throw std::runtime_error("Resource Lab did not open");
                key_event(SDLK_N);continue;
            }
            if(iteration==24) {
                panel.click(64,88,machine->cpu,machine->coverage,machine->bus);
                if(!panel.resourcePixel.valid() ||
                   machine->coverage.provenance().at(panel.resource_address()).count<2)
                    throw std::runtime_error("Resource Lab pixel lineage missing: frame="+std::to_string(machine->bus.video().frames())+" valid="+std::to_string(panel.resourcePixel.valid())+" address="+hex(panel.resource_address())+" count="+std::to_string(machine->coverage.provenance().at(panel.resource_address()).count)+" coverage="+std::to_string(machine->coverage.observed()));
                panel.click(560,250,machine->cpu,machine->coverage,machine->bus);
                if(panel.resourceOpen||panel.cell==0) throw std::runtime_error("Resource Lab ROM link failed");
                key_event(SDLK_B,SDL_KMOD_SHIFT);key_event(SDLK_N);continue;
            }
            if(iteration==25) {
                if(!panel.timeOpen||machine->timeline.last()!=3) throw std::runtime_error("Time Travel did not record");
                key_event(SDLK_LEFTBRACKET);continue;
            }
            if(iteration==26) {
                if(machine->bus.video().frames()!=2||machine->timeline.current()!=2||
                    machine_hash(machine->bus,machine->cpu.state)!=machine->timeline.current_hash())
                    throw std::runtime_error("Time Travel rewind hash mismatch");
                key_event(SDLK_RIGHTBRACKET);continue;
            }
            if(iteration==27) {
                if(machine->bus.video().frames()!=3||machine->timeline.current()!=3||
                    machine_hash(machine->bus,machine->cpu.state)!=machine->timeline.current_hash())
                    throw std::runtime_error("Time Travel forward hash mismatch");
                key_event(SDLK_LEFTBRACKET);continue;
            }
            if(iteration==28) {
                key_event(SDLK_N);continue;
            }
            if(iteration==29) {
                if(machine->timeline.current()!=3||machine->timeline.last()!=3) throw std::runtime_error("Time Travel branch failed");
                key_event(SDLK_G);
                for(char ch:std::string_view("06000000"))key_event(SDL_Keycode(ch));
                key_event(SDLK_RETURN);continue;
            }
            if(iteration==30) {
                if(!panel.timeWatch || panel.timeWatch->address!=vram_base || panel.timeWatch->frame!=3)
                    throw std::runtime_error("Time Travel memory inspector failed");
                key_event(SDLK_M,SDL_KMOD_SHIFT);key_event(SDLK_R);continue;
            }
            if(iteration==31 || iteration==32) {
                if(!panel.modOpen||!panel.modSession)throw std::runtime_error("RetroMod did not open");
                key_event(SDLK_N);continue;
            }
            if(iteration==33) {
                panel.click(64,88,machine->cpu,machine->coverage,machine->bus);
                if(!panel.modColorCount||!panel.modPalette[0])throw std::runtime_error("RetroMod verified RGB bitmap origin missing");
                originalModHash=machine_hash(machine->bus,machine->cpu.state);
                testModOffset=*panel.modPalette[0];
                key_event((panel.mod_color(0)&31)==31?SDLK_1:SDLK_2);continue;
            }
            if(iteration==34) {
                if(!panel.modChanged||machine_hash(machine->bus,machine->cpu.state)!=originalModHash)
                    throw std::runtime_error("RetroMod edit isolation failed");
                key_event(SDLK_U);continue;
            }
            if(iteration==35) {
                if(panel.modChanged)throw std::runtime_error("RetroMod undo failed");
                key_event(SDLK_J);continue;
            }
            if(iteration==36) {
                if(!panel.modChanged)throw std::runtime_error("RetroMod redo failed");
                key_event(SDLK_V);continue;
            }
            if(iteration==37) {
                if(!panel.modStatus.starts_with("Exported retrolab-mod-"))throw std::runtime_error("RetroMod export failed");
                auto file=panel.modStatus.substr(9);
                auto patch=read_mod_file(file);
                auto output=apply_patch(panel.modSession->original(),patch);
                std::filesystem::remove(file);
                if(!std::equal(output.begin(),output.end(),panel.modSession->image().begin()))throw std::runtime_error("RetroMod export round-trip failed");
                panel.modSession->reset();panel.import_mod(patch,false);
                if(!std::equal(output.begin(),output.end(),panel.modSession->image().begin()))throw std::runtime_error("RetroMod import failed");
                key_event(SDLK_P);continue;
            }
            if(iteration==38) {
                if(!modOriginal||machine_hash(modOriginal->bus,modOriginal->cpu.state)!=originalModHash||
                   machine->bus.peek(rom_base+uint32_t(testModOffset),2)==modOriginal->bus.peek(rom_base+uint32_t(testModOffset),2))
                    throw std::runtime_error("RetroMod detached playable preview failed");
                key_event(SDLK_M,SDL_KMOD_SHIFT);continue;
            }
            if(iteration==39) {
                if(modOriginal||!panel.modOpen||machine_hash(machine->bus,machine->cpu.state)!=originalModHash||!panel.modChanged)
                    throw std::runtime_error("RetroMod original machine restoration failed");
                break;
            }
            SDL_Event key{};
            key.type = SDL_EVENT_KEY_DOWN;
            key.key.key = iteration == 1 ? SDLK_D : iteration == 2 ? SDLK_I : SDLK_W;
            require(SDL_PushEvent(&key));
            if (iteration == 2) {
                key.key.key = SDLK_N;
                require(SDL_PushEvent(&key));
                key.key.key = SDLK_EQUALS;
                require(SDL_PushEvent(&key));
            }
        }
        deadline += uint64_t(1e9 * 280896 / 16777216 / (paused ? 1 : rates[speed]));
        auto now = SDL_GetTicksNS();
        if (now < deadline)
            SDL_DelayPrecise(deadline - now);
        else
            deadline = now;
    }
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
}
} // namespace
int main(int argc, char** argv) {
    try {
        Aspect aspect = Aspect::original;
        if (argc > 1 && std::string_view(argv[1]) == "--aspect") {
            if (argc < 3)
                throw std::runtime_error("Expected 3:2, 16:10 or 16:9");
            std::string_view ratio = argv[2];
            if (ratio == "16:9")
                aspect = Aspect::wide9;
            else if (ratio == "16:10")
                aspect = Aspect::wide10;
            else if (ratio != "3:2")
                throw std::runtime_error("Expected 3:2, 16:10 or 16:9");
            argc -= 2;
            argv += 2;
        }
        if (argc > 1 && std::string_view(argv[1]) == "--png") {
            if (argc < 4 || argc > 6)
                throw std::runtime_error("Usage: --png ROM|--demo FILE.png [FRAMES [VECTORS]]");
            Machine m(argv[2], argc > 5 ? argv[5] : nullptr);
            unsigned frames = 2;
            if (argc > 4) {
                std::string_view arg(argv[4]);
                auto [end, err] = std::from_chars(arg.begin(), arg.end(), frames);
                if (err != std::errc{} || end != arg.end())
                    throw std::runtime_error("Invalid frame count");
            }
            if (!frames || frames > 10000)
                throw std::runtime_error("Frames must be 1..10000");
            while (frames--)
                m.step_frame();
            Pixels pixels;
            copy_rgb_frame(m, pixels, aspect);
            save(pixels, argv[3], aspect);
            return 0;
        }
        if (argc == 2 && (std::string_view(argv[1]) == "--audio-test" ||
                          std::string_view(argv[1]) == "--audio-smoke")) {
            studio_audio_test(std::string_view(argv[1]) == "--audio-test");
            SDL_Quit();
            return 0;
        }
        bool smoke = argc == 2 && std::string_view(argv[1]) == "--smoke";
        bool inspect = argc == 2 && std::string_view(argv[1]) == "--debug-shot";
        bool debug = argc > 1 && std::string_view(argv[1]) == "--debug";
        int pos = debug ? 2 : 1;
        studio(argc > pos && !smoke && !inspect ? argv[pos] : "--demo",
               argc > pos + 1 ? argv[pos + 1] : nullptr, smoke, inspect, debug, aspect);
        SDL_Quit();
        return 0;
    } catch (const std::exception& err) {
        std::cerr << err.what() << '\n';
        SDL_Quit();
        return 1;
    }
}
