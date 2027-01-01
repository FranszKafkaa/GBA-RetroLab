#include "internal/panel.hpp"
#include "internal/panel_paint.hpp"
#include <charconv>
#include <cctype>
#include <algorithm>
#include <thread>
#include <chrono>

namespace retro {
using namespace panel_paint;

void Panel::reset_text_ocr() {
    reset_text_origin();
    textJob={};
    textOcrFrame=textJobFrame=textAccurateFrame=UINT64_MAX;
    textApplied=false;
    textWords.clear();
    textDetected.reset();
    textPickPending=false;
    textManual=false;
    textDetails=false;
}

void Panel::poll_text_ocr(const Bus& bus,bool paused) {
    if (!text_ocr_available() || textManual) return;
    auto frame=bus.video().frames();
    if (textJob.valid() && textJob.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        std::vector<RecognizedWord> result;
        try { result=textJob.get(); } catch (...) {}
        if(textJobFrame==frame) {
            if(!textJobAccurate || !result.empty()) textWords=std::move(result);
            textOcrFrame=frame;
            if(textJobAccurate) textAccurateFrame=frame;
            if((textPickPending||textDetected) && textLab.selected_frame==frame &&
                !textEditing && textLab.pending.empty() && !textApplied && !textPreview && !source_pending()) {
                textPickPending=false;
                select_text_at(bus,textPickX,textPickY);
            }
        }
    }
    if(!paused || !bus.video().has_source_frame() || textAccurateFrame==frame || textJob.valid())
        return;
    // The quick pass gives a provisional selection; refine in the background.
    // Copy the already-rendered frame; neither request touches the live Bus.
    textJobFrame=frame;
    textJobAccurate=textOcrFrame==frame;
    std::packaged_task<std::vector<RecognizedWord>()> task(
        [pixels=bus.video().frame(),accurate=textJobAccurate] {return recognize_words(pixels,accurate);});
    textJob=task.get_future();
    std::thread(std::move(task)).detach();
}

void Panel::select_text_at(const Bus& bus,int x,int y) {
    textDetected.reset();
    sourceCandidates.clear(); sourceConfirmed.reset(); sourceRaster.reset(); sourceReader=0;
    textPickX=x; textPickY=y;
    textApplied=false;
    auto frame=bus.video().frames();
    if(!textManual && textOcrFrame==frame) {
        if(auto word=word_at(textWords,x,y)) {
            textDetected=*word;
            textLab.select_recognized_word(bus,word->bounds,x,y);
            refresh_source_candidates(bus);
            textPickPending=false;
            return;
        }
    }
    textLab.select(bus,x,y);
    textPickPending=!textManual && text_ocr_available() && textAccurateFrame!=frame;
    if(textPickPending)
        textLab.status="Recognizing text locally... selected pixel will resolve automatically.";
}

void Panel::click_text(int x,int y,Bus& bus,bool extend) {
    int panel_x=x-extra;
    if(panel_x>=550 && panel_x<1080 && y>=232 && y<268) {
        if(panel_x<724) text_key(SDLK_RETURN,bus);
        else if(panel_x<899 && !textEditing && textLab.pending.empty()) text_key(SDLK_U,bus);
        else if(panel_x>=899) text_key(SDLK_ESCAPE,bus);
        return;
    }
    if(panel_x>=550 && panel_x<1080 && y>=288 && y<318) {
        if(panel_x<810) text_key(SDLK_G,bus);
        else text_key(SDLK_B,bus);
        return;
    }
    if(textEditing || !textLab.pending.empty() || source_pending()) return;
    if(x>=24 && x<504+extra && y>=48 && y<368) {
        int sx=(x-24)/2-extra/4,sy=(y-48)/2;
        if(sx<0 || sx>=Video::width) return;
        int origin_x=textLab.focus.kind==Video::PixelKind::bitmap?(textLab.x/8)*8:textLab.focus.screen_x;
        int origin_y=textLab.focus.kind==Video::PixelKind::bitmap?(textLab.y/8)*8:textLab.focus.screen_y;
        if(extend && textLab.focus.valid() && sy>=origin_y && sy<origin_y+8 && sx>=origin_x) {
            textDetected.reset();
            textPickPending=false;
            textManual=true; textSourceMode=false;
            textLab.resize(bus,unsigned((sx-origin_x)/8+1));
        } else select_text_at(bus,sx,sy);
        textPreview=false; textDirty=true;
    }
}

void Panel::close_text() {
    textOpen = textEditing = textValueEdit = textSharedEdit = textPreview = false;
    textInput.clear();
    reset_text_ocr();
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
    if(source_pending()) {
        if(key==SDLK_ESCAPE) {
            if(sourceCancel)sourceCancel->store(true);
            sourceCancel.reset();
            sourceJob={};sourcePreview.reset();sourceVerifyRequested=sourceApplyRequested=false;
            sourceConfirmed.reset();sourceReader=0;
            textLab.status="Source preview cancelled.";textDirty=true;
        } else if(key==SDLK_RETURN && sourcePreview) sourceApplyRequested=true;
        return true;
    }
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
            if(textSourceMode) {
                textEditing=false;
                sourceVerifyRequested=true;
                textPreview=false;
                textDirty=true;
                return true;
            }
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
            textApplied = textPreview;
            textDirty = true;
        } else if (key == SDLK_ESCAPE) {
            textLab.cancel();
            textPreview = false;
            textDirty = true;
        }
        return true;
    }
    switch (key) {
    case SDLK_G:
        textDetails=!textDetails;
        return true;
    case SDLK_B:
        textSourceMode=!textSourceMode;
        textManual=false;
        textApplied=false;
        if(textDetected && textLab.selected_frame==bus.video().frames()) refresh_source_candidates(bus);
        if(!textSourceMode) textLab.status="Visual word editor. B returns to original strings.";
        return true;
    case SDLK_C:
        textManual=!textManual;
        textSourceMode=!textManual;
        textDetected.reset();
        textPickPending=false;
        textLab.word_bounds.reset();
        textLab.cells.clear();
        textLab.focus={};
        textLab.status=textManual?"Manual cells: click a pixel, then Shift+click or [ ].":"Original strings: click a recognized word.";
        return true;
    case SDLK_ESCAPE:
        textDetected.reset();
        textPickPending=false;
        textLab.cancel();
        textLab.focus={};
        textLab.word_bounds.reset();
        textLab.cells.clear();
        textPreview=false;
        textDirty=true;
        return true;
    case SDLK_LEFTBRACKET:
    case SDLK_RIGHTBRACKET:
        textDetected.reset();
        textPickPending=false;
        textManual=true; textSourceMode=false;
        if (textLab.resize(bus, key == SDLK_LEFTBRACKET ? std::max(1u, textLab.length - 1) :
                                                       std::min(30u, textLab.length + 1))) {
            textPreview = false;
            textDirty = true;
        }
        return true;
    case SDLK_RETURN:
    case SDLK_S:
    case SDLK_V:
        if(textSourceMode) {
            if(key!=SDLK_RETURN){textLab.status="Original string mode. B switches to visual tools.";return true;}
            if(!textDetected || textLab.selected_frame!=bus.video().frames()) {
                textLab.status="Click a recognized word first.";return true;
            }
            if(sourceCandidates.empty()) {
                textLab.status=sourceRaster?"Pre-rendered caption; there is no verified editable string.":"No original string found. No graphics will be changed.";return true;
            }
            textInput.clear(); textEditing=true; textValueEdit=textSharedEdit=false;
            textLab.status="Type the same number of characters; Enter verifies via replay.";
            return true;
        }
        if (!textLab.focus.valid()) {
            textLab.status = "First select a visible pixel.";
            return true;
        }
        if (textDetected && !textLab.word_bounds && key != SDLK_V) {
            textLab.status="Word recognized, but not safely editable. C switches to manual cells.";
            return true;
        }
        if (textPickPending && key != SDLK_V) {
            textLab.status="Wait for recognition, or press C for manual cells.";
            return true;
        }
        textValueEdit = key == SDLK_V;
        textSharedEdit = key == SDLK_S;
        textInput.clear();
        textEditing = true;
        textLab.status = textValueEdit ? "Hex value: Enter previews, Esc cancels." :
            (textLab.word_bounds ? "Type replacement; Enter previews the whole word." :
             "Type replacement (ASCII; 1 character per 8x8 cell).");
        return true;
    case SDLK_U:
        if(textSourceMode && sourceUndoAvailable){sourceUndoRequested=true;return true;}
        if(textSourceMode){textLab.status="No applied source edit to undo.";return true;}
        textPreview = textLab.revert(bus);
        if(textPreview) {textApplied=false; textInput.clear();}
        textDirty = true;
        return true;
    default:
        return false;
    }
}
void Panel::draw_text_selection(SDL_Renderer* r) const {
    if(textDetected) {
        const auto b=textDetected->bounds;
        SDL_FRect rect{float(24+extra/2+b.left*2),float(48+b.top*2),
                       float((b.right-b.left)*2),float((b.bottom-b.top)*2)};
        color(r,textLab.pending.empty()&&!sourcePreview?teal:amber);
        SDL_RenderRect(r,&rect);
        return;
    }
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
    auto message=[&](int x,int y,int c,const std::string& value) {
        // SDL debug text is ASCII. Never reinterpret UTF-8 bytes as addresses.
        std::string printable;
        for(unsigned char ch:value) printable+=ch>=32&&ch<127?char(ch):'?';
        if(printable.size()>64) printable=printable.substr(0,61)+"...";
        label(r,x,y,c,printable);
    };
    box(r,534,48,562,646,surface);
    message(550,66,teal,textSourceMode?"TEXT LAB / ORIGINAL STRING":"TEXT LAB / VISUAL WORD EDITOR");
    message(550,88,muted,textSourceMode?"Click text. Source bytes are verified by replay.":"Click a word in the game. C switches to manual cells.");
    const bool current=textLab.selected_frame==bus.video().frames();
    const bool detected=textDetected.has_value() && current;
    box(r,550,112,530,108,active);
    message(560,123,muted,"DETECTED TEXT");
    std::string original=detected?textDetected->text:
        textManual?"MANUAL CELL MODE":!text_ocr_available()?"OCR UNAVAILABLE":
        textJob.valid()?"RECOGNIZING...":textLab.focus.valid()?"NO WORD RECOGNIZED":"CLICK A WORD";
    message(560,145,detected?teal:ink,original);
    message(560,173,muted,"REPLACE WITH");
    message(560,194,ink,textEditing?textInput+"_":(!textLab.pending.empty()||textApplied||source_pending())?textInput:
        "Select text, then Enter or click Edit.");
    auto button=[&](int x,int width,const char* text,int c) {
        box(r,x,232,width,36,c);
        message(x+10,246,ink,text);
    };
    const bool no_source=textSourceMode&&detected&&sourceCandidates.empty()&&!source_pending();
    button(550,170,no_source?(sourceRaster?"RASTER ONLY":"NO STRING FOUND"):
        sourceJob.valid()?"VERIFYING...":textEditing?(textSourceMode?"VERIFY / ENTER":"PREVIEW / ENTER"):
        (!textLab.pending.empty()||sourcePreview)?"APPLY / ENTER":"EDIT / ENTER",no_source?empty:active);
    button(725,170,"UNDO / U",empty);
    button(900,180,"CANCEL / ESC",empty);
    box(r,550,288,260,30,active);
    message(560,300,teal,textDetails?"G  HIDE MEMORY DETAILS":"G  SHOW MEMORY DETAILS");
    box(r,815,288,265,30,empty);
    message(825,300,ink,textSourceMode?"B  VISUAL EDITOR":"B  ORIGINAL STRINGS");
    const auto& s=textLab.focus;
    if(textSourceMode) {
        if(sourceConfirmed) {
            const auto& c=*sourceConfirmed;
            message(550,344,teal,"SOURCE CONFIRMED BY REPLAY + OCR");
            message(550,370,ink,addr(c.address)+(c.address>=rom_base?"  ROM (SESSION COPY)":"  RAM"));
            message(550,395,muted,"RENDERER READ PC "+addr(sourceReader));
            message(550,420,ink,c.context);
            if(sourcePreview) message(550,450,amber,"Preview is a cloned game state. Enter applies.");
        } else if(detected && sourceRaster) {
            message(550,342,amber,"MATCHING PRE-RENDERED TEXT GRAPHIC");
            message(550,365,teal,"ROM "+addr(sourceRaster->source)+"  LZ77");
            message(550,389,ink,"DECOMPRESSED TO "+addr(sourceRaster->destination)+" / "+num(sourceRaster->length)+" BYTES");
            message(550,414,ink,"LINE RASTER MATCH: "+num(sourceRaster->match_percent)+"%");
            message(550,443,muted,"This caption is stored as graphics, not a verified string.");
            message(550,467,muted,"Original-string Apply is unavailable.");
        } else if(detected) {
            message(550,342,sourceCandidates.empty()?amber:teal,
                sourceCandidates.empty()?"ORIGINAL STRING NOT LOCATED":num(sourceCandidates.size())+" WORD CANDIDATE(S) / NOT VERIFIED");
            for(unsigned i=0;i<std::min<size_t>(sourceCandidates.size(),textDetails?5:2);++i) {
                const auto& c=sourceCandidates[i];
                int y=367+int(i)*35;
                message(550,y,ink,addr(c.address)+(c.address>=rom_base?" ROM ":" RAM ")+(c.encoding==TextEncoding::ascii?"ASCII":"UTF-16LE")+(c.context_match?"  CONTEXT":"  WORD ONLY"));
                message(550,y+16,muted,c.context);
            }
        } else {
            message(550,342,ink,"1. Click a recognized word.");
            message(550,365,ink,"2. Type a same-length replacement.");
            message(550,388,ink,"3. Verify by replay; only then Apply.");
        }
        message(550,552,muted,"B: visual word tools   C: manual graphics cells");
        message(550,573,muted,"N: next frame   Space: run");
    } else if(textDetails && s.valid()) {
        using K=Video::PixelKind;
        std::string kind=s.kind==K::object?"OBJ "+num((s.reference-oam_base-4)/8):
            s.kind==K::bitmap?"BITMAP BG"+num(s.layer):
            (s.kind==K::affine?"AFFINE BG":"BG")+num(s.layer);
        message(550,333,ink,kind+"  "+num(s.bpp)+"BPP   PIXEL ("+num(textLab.x)+","+num(textLab.y)+")");
        message(550,355,muted,"MAP / OAM / PIXEL REF");message(820,355,teal,addr(s.reference));
        message(550,377,muted,"GRAPHIC DATA");message(820,377,teal,addr(s.graphic));
        message(550,399,muted,"PIXEL BYTE ADDRESS");message(820,399,teal,addr(s.pixel));
        message(550,421,muted,"PALETTE / TILE STYLE");
        message(820,421,ink,num(s.palette)+" / "+addr(s.entry));
        auto evidence=[&](int y,uint32_t at,const char* name) {
            auto ev=cov.video_write(at);
            message(550,y,muted,name);
            bool valid=tracking&&ev.valid&&bus.peek(at&~1u,2)==ev.value;
            if(!valid){message(820,y,amber,"UNKNOWN / STALE");return;}
            message(820,y,blue,addr(ev.pc)+(ev.channel>=0?" DMA"+num(ev.channel):" CPU"));
            if(ev.source) message(550,y+18,teal,"DIRECT DMA SOURCE "+addr(ev.source));
        };
        evidence(445,s.reference,"LAST REF WRITE PC");
        evidence(485,s.pixel,"LAST PIXEL WRITE PC");
        message(550,525,ink,"CELLS "+num(textLab.cells.size())+"  FRAME "+num(textLab.selected_frame));
        for(unsigned i=0;i<std::min<size_t>(textLab.cells.size(),6);++i) {
            const auto& cell=textLab.cells[i];
            message(550,540+int(i)*12,muted,num(i+1)+" "+addr(cell.reference)+"  VRAM "+addr(cell.graphic));
        }
    } else {
        if(detected) {
            auto percent=int(textDetected->confidence*100+0.5f);
            message(550,342,teal,(textAccurateFrame==bus.video().frames()?"RECOGNIZED WORD  /  ":"QUICK OCR (REFINING) / ")+num(percent)+"% CONFIDENCE");
            message(550,365,textLab.word_bounds?ink:amber,textLab.word_bounds?
                "Full word selected, including all tile rows.":
                "Recognized, but this word is not safely editable.");
            message(550,393,muted,"Visual text, not proven ROM string. ASCII replacement.");
        } else {
            message(550,342,ink,"1. Click the word you want to change.");
            message(550,365,ink,"2. Enter a replacement; Preview first.");
            message(550,388,ink,"3. Apply or cancel. Undo restores memory.");
        }
        message(550,433,muted,"C: manual cells   Shift+click / [ ]: extend row");
        message(550,454,muted,"V: hex value   S: shared edit (may affect other uses)");
        message(550,475,muted,"N: next frame   Space: run");
        if(!current && s.valid()) message(550,502,amber,"FRAME ADVANCED: click the current word again.");
    }
    std::string status=textLab.status;
    for(int line=0;line<3&&!status.empty();++line) {
        size_t n=std::min<size_t>(64,status.size());
        if(n<status.size()) {auto split=status.rfind(' ',n);if(split!=std::string::npos&&split>0)n=split+1;}
        message(550,(textDetails?612:590)+line*16,amber,status.substr(0,n));status.erase(0,n);
    }
    message(550,660,muted,textSourceMode?"Original bytes only; no ROM file is changed.":"Live visual edits are temporary; games may redraw.");
    message(550,680,muted,textSourceMode?"No evidence? Apply stays unavailable.":"Original ROM text/encoding: unknown until traced.");
}
} // namespace retro
