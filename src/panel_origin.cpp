#include "internal/panel.hpp"
#include <algorithm>
#include <chrono>
#include <cctype>
#include <thread>

namespace retro {
namespace {
std::string folded(std::string_view s) {
    std::string out;
    for(unsigned char ch:s)out+=char(std::toupper(ch));
    return out;
}
bool confirms(const RecognizedWord& word,std::string_view expected,TextBounds bounds) {
    const auto b=word.bounds;
    return word.confidence>=0.4f&&folded(word.text)==folded(expected)&&
        b.right>bounds.left-24&&b.left<bounds.right+24&&
        b.bottom>bounds.top-8&&b.top<bounds.bottom+8;
}
// Only CPU-emulated source modifications are tested here. No tile patching.
TextReplayResult verify(TextHistory history,std::unique_ptr<Bus> live,CpuState state,
                        std::vector<TextCandidate> candidates,std::string original,
                        std::string replacement,TextBounds bounds,const std::shared_ptr<std::atomic_bool>& cancel) {
    TextReplayResult last;
    unsigned tried=0;
    for(auto& candidate:candidates) {
        if(cancel->load()||++tried>8)break;
        last=replay_text_source(history,*live,state,candidate,original,replacement,bounds,cancel.get());
        if(cancel->load()) {last.preview.reset();break;}
        if(!last.preview)continue;
        auto words=recognize_words(last.preview->video().frame(),true);
        if(std::any_of(words.begin(),words.end(),[&](const auto& w){return confirms(w,replacement,bounds);})) {
            last.status="Original string verified by replay and OCR. Enter applies.";
            return last;
        }
        last.preview.reset();
        last.status="Source read changed pixels, but OCR could not confirm replacement.";
    }
    if(last.status.empty())last.status="No original string verified in the recent history.";
    return last;
}
} // namespace

void Panel::reset_text_origin() {
    if(sourceCancel)sourceCancel->store(true);
    sourceCancel.reset();
    sourceJob={};
    sourcePreview.reset();
    sourceCandidates.clear();
    sourceConfirmed.reset();
    sourceReader=0;
    sourceVerifyRequested=sourceApplyRequested=sourceUndoRequested=false;
    textSourceMode=true;
}
void Panel::refresh_source_candidates(const Bus& bus) {
    sourceCandidates.clear();
    sourceConfirmed.reset();
    sourceReader=0;
    if(!textSourceMode||!textDetected)return;
    sourceCandidates=find_text_sources(bus,textDetected->text);
    textLab.status=sourceCandidates.empty()?
        "Original string not found. Encoded/compressed text may require further tracing.":
        "Exact byte candidates found; Enter tests the original string in replay.";
}
void Panel::start_source_preview(const TextHistory& history,const Bus& bus,const CpuState& cpu) {
    sourceVerifyRequested=false;
    if(!textDetected||sourceCandidates.empty()||!text_ocr_available()) {
        textLab.status="No readable original string to verify.";return;
    }
    if(textDetected->text.size()!=textInput.size()||textInput==textDetected->text) {
        textLab.status="Enter a different replacement of exactly the same length.";return;
    }
    if(history.checkpoints().empty()) {
        textLab.status="No history. Reopen the screen and select the word quickly.";return;
    }
    sourceExpectedCycles=bus.cycles();
    sourceExpectedCpu=cpu;
    auto copy=std::make_unique<Bus>(bus);
    copy->set_trace(nullptr);
    copy->set_pcm_capture(false);
    copy->set_direct_sound_capture(false);
    TextHistory inputs=history;
    auto candidates=sourceCandidates;
    auto original=textDetected->text,replacement=textInput;
    auto bounds=textDetected->bounds;
    sourceCancel=std::make_shared<std::atomic_bool>(false);
    std::packaged_task<TextReplayResult()> task(
        [inputs=std::move(inputs),copy=std::move(copy),cpu,candidates=std::move(candidates),
         original=std::move(original),replacement=std::move(replacement),bounds,cancel=sourceCancel]()mutable {
            return verify(std::move(inputs),std::move(copy),cpu,std::move(candidates),
                          std::move(original),std::move(replacement),bounds,cancel);
        });
    sourceJob=task.get_future();
    std::thread(std::move(task)).detach();
    textLab.status="Replaying and checking the actual string. No live changes yet.";
}
void Panel::poll_source_preview(const Bus& bus,const CpuState& cpu) {
    if(!sourceJob.valid()||sourceJob.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
    try{
        auto result=sourceJob.get();
        if(!source_current(bus,cpu)){textLab.status="Game state advanced; replay discarded.";return;}
        textLab.status=result.status;
        if(result.preview) {
            sourceConfirmed=result.candidate;sourceReader=result.read_pc;
            sourcePreview=std::move(result);textDirty=true;
        }
    }catch(const std::exception& e){textLab.status=std::string("Source verification failed: ")+e.what();}
}
} // namespace retro
