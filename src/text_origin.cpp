#include "retrolab/text_origin.hpp"
#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace retro {
namespace {
constexpr unsigned max_candidates=24;
bool printable(uint8_t c){return c>=32&&c<127;}
std::vector<uint8_t> encoded(std::string_view text,TextEncoding encoding) {
    if(text.empty()||text.size()>64||!std::all_of(text.begin(),text.end(),[](unsigned char c){return printable(c);}))
        return {};
    std::vector<uint8_t> bytes;
    for(auto c:text){bytes.push_back(uint8_t(c));if(encoding==TextEncoding::utf16le)bytes.push_back(0);}
    return bytes;
}
bool word_character(unsigned char c) {
    return std::isalnum(c)||c=='_';
}
std::string normalized_token(std::string_view text) {
    std::string token;
    for(unsigned char c:text)if(word_character(c))token+=char(std::tolower(c));
    return token;
}
struct SourceContext {
    std::string left,right;
    bool word_boundary=true;
};
SourceContext surrounding(std::span<const uint8_t> region,size_t offset,size_t length,
                          TextEncoding encoding,std::string_view word) {
    SourceContext result;
    const unsigned step=encoding==TextEncoding::ascii?1:2;
    auto character=[&](size_t at)->char {
        if(at+step>region.size()||(step==2&&region[at+1]!=0)||!printable(region[at]))return 0;
        return char(region[at]);
    };
    for(size_t at=offset;at>=step&&result.left.size()<48;) {
        at-=step;char c=character(at);if(!c)break;
        result.left.insert(result.left.begin(),c);
    }
    for(size_t at=offset+length;at<region.size()&&result.right.size()<48;at+=step) {
        char c=character(at);if(!c)break;result.right+=c;
    }
    if(!result.left.empty()&&word_character(word.front())&&word_character(result.left.back()))
        result.word_boundary=false;
    if(!result.right.empty()&&word_character(word.back())&&word_character(result.right.front()))
        result.word_boundary=false;
    return result;
}
std::string adjacent_token(std::string_view context,bool left) {
    if(left) {
        size_t end=context.size();
        while(end&&!word_character(context[end-1]))--end;
        size_t begin=end;
        while(begin&&word_character(context[begin-1]))--begin;
        return normalized_token(context.substr(begin,end-begin));
    }
    size_t begin=0;
    while(begin<context.size()&&!word_character(context[begin]))++begin;
    size_t end=begin;
    while(end<context.size()&&word_character(context[end]))++end;
    return normalized_token(context.substr(begin,end-begin));
}
unsigned canonical(uint32_t a) {
    if(a>=rom_base&&a<0x0e000000)return rom_base+(a&0x1ffffff);
    if((a>>24)==2)return ewram_base+(a&0x3ffff);
    if((a>>24)==3)return iwram_base+(a&0x7fff);
    return a;
}
bool bytes_equal(const Bus& bus,uint32_t address,std::span<const uint8_t> bytes) {
    const auto base=address>=rom_base&&address<0x0a000000?rom_base:address&0xff000000;
    auto region=bus.text_region(base);
    if(region.empty()||uint64_t(address-base)+bytes.size()>region.size())return false;
    return std::equal(bytes.begin(),bytes.end(),region.begin()+(address-base));
}
std::unique_ptr<Bus> detached(const Bus& original,bool pixels) {
    auto bus=std::make_unique<Bus>(original);
    bus->set_trace(nullptr);
    bus->set_direct_sound_capture(false);
    bus->set_pcm_capture(false);
    bus->set_pixel_capture(pixels);
    return bus;
}
struct CandidateWatch final:TraceSink {
    uint32_t address{},read_pc{};
    unsigned size{};
    bool changed{},patched{};
    void on_access(const AccessEvent& e) override {
        if(e.kind==AccessKind::fetch)return;
        auto at=canonical(e.address);
        if(at>=address+size||uint64_t(at)+e.width<=address)return;
        if(e.kind==AccessKind::write)changed=true;
        else if(patched&&!read_pc)read_pc=e.pc;
    }
};
bool replay_inputs(const TextHistory& history,Bus& bus,Cpu& cpu,uint64_t end,
                   CandidateWatch* watch=nullptr,std::span<const uint8_t> original={},
                   std::span<const uint8_t> replacement={}, const std::atomic_bool* cancel=nullptr) {
    auto patch_if_ready=[&] {
        if(!watch||!watch->changed)return;
        watch->changed=false;
        if(!bytes_equal(bus,watch->address,original))return;
        if(watch->address>=rom_base) {
            watch->patched=bus.patch_rom(watch->address,replacement);
        } else {
            for(unsigned i=0;i<replacement.size();++i)
                bus.patch_ram(watch->address+i,1,replacement[i]);
            watch->patched=true;
        }
    };
    patch_if_ready();
    for(const auto& input:history.inputs()) {
        if(cancel&&cancel->load())return false;
        if(input.frame<bus.video().frames())continue;
        if(bus.video().frames()==end)break;
        if(input.frame!=bus.video().frames())return false;
        auto frame=bus.video().frames();
        bus.set_keys(input.keys);
        unsigned steps=0;
        while(bus.video().frames()==frame) {
            if(++steps>2000000)return false;
            cpu.step();
            patch_if_ready(); // never mutate RAM inside the CPU's instruction
        }
        if(bus.video().frames()>end)return false;
    }
    return bus.video().frames()==end;
}
bool baseline_matches(const Bus& a,const CpuState& ac,const Bus& b,const CpuState& bc) {
    return a.cycles()==b.cycles()&&a.video().frames()==b.video().frames()&&ac==bc&&
        a.video().frame()==b.video().frame()&&
        std::ranges::equal(a.text_region(ewram_base),b.text_region(ewram_base))&&
        std::ranges::equal(a.text_region(iwram_base),b.text_region(iwram_base));
}
} // namespace

std::vector<TextCandidate> find_text_sources(const Bus& bus,std::string_view word,std::string_view previous,std::string_view next) {
    std::vector<TextCandidate> out,fallback;
    if(word.size()<2)return out;
    const auto before=normalized_token(previous),after=normalized_token(next);
    const bool has_neighbors=!before.empty()||!after.empty();
    for(auto base:{ewram_base,iwram_base,rom_base}) {
        auto region=bus.text_region(base);
        unsigned count=0;
        for(auto encoding:{TextEncoding::ascii,TextEncoding::utf16le}) {
            auto needle=encoded(word,encoding);
            if(needle.empty()||region.size()<needle.size())continue;
            auto it=region.begin()+(base==rom_base?std::min<size_t>(0xc0,region.size()):0);
            unsigned encoding_matches=0,fallback_matches=0;
            while((it=std::search(it,region.end(),needle.begin(),needle.end()))!=region.end()) {
                const auto offset=unsigned(it-region.begin());
                auto context=surrounding(region,offset,needle.size(),encoding,word);
                ++it;
                if(!context.word_boundary)continue;
                const bool context_match=(!before.empty()&&adjacent_token(context.left,true)==before)||
                    (!after.empty()&&adjacent_token(context.right,false)==after);
                TextCandidate candidate{base+offset,encoding,context.left+std::string(word)+context.right,context_match};
                // Common short tokens without matching neighbors are noisy.
                // Longer isolated labels (e.g. a player name) may genuinely
                // be stored separately; retain only as a lower-priority fallback.
                if(has_neighbors&&!context_match) {
                    if(word.size()>=4&&fallback_matches<4&&fallback.size()<max_candidates) {
                        ++fallback_matches;fallback.push_back(std::move(candidate));
                    }
                    continue;
                }
                out.push_back(std::move(candidate));
                ++encoding_matches;++count;
                if(encoding_matches>=4||count>=8||out.size()>=max_candidates)break;
            }
            if(out.size()>=max_candidates)return out;
        }
    }
    return out.empty()?std::move(fallback):std::move(out);
}

void TextHistory::remember(const Bus& bus,const CpuState& cpu,uint16_t keys) {
    const auto frame=bus.video().frames();
    if(!inputs_.empty()&&frame<=inputs_.back().frame)clear();
    if(checkpoints_.empty()||frame-checkpoints_.back().frame>=interval) {
        auto snapshot=detached(bus,false);
        checkpoints_.push_back({std::shared_ptr<const Bus>(std::move(snapshot)),cpu,frame});
    }
    while(checkpoints_.size()>1&&frame-checkpoints_.front().frame>=window)
        checkpoints_.pop_front();
    while(!inputs_.empty()&&inputs_.front().frame<checkpoints_.front().frame)
        inputs_.pop_front();
    inputs_.push_back({frame,keys});
}

TextReplayResult replay_text_source(const TextHistory& history,const Bus& live,const CpuState& live_cpu,
                                    TextCandidate candidate,std::string_view original,
                                    std::string_view replacement,TextBounds bounds,const std::atomic_bool* cancel) {
    TextReplayResult result;
    result.candidate=candidate;
    auto before=encoded(original,candidate.encoding),after=encoded(replacement,candidate.encoding);
    if(!bounds.valid()||before.empty()||before.size()!=after.size()||before==after||
        !bytes_equal(live,candidate.address,before)) {
        result.status="Source changed, or replacement must be different and same encoded length.";
        return result;
    }
    if(history.checkpoints().empty()||history.inputs().empty()) {
        result.status="No recent replay history. Reopen the game screen and try again.";
        return result;
    }
    const auto& checkpoint=history.checkpoints().front();
    const auto target=live.video().frames();
    if(target<=checkpoint.frame||target-checkpoint.frame>TextHistory::window+1) {
        result.status="Selected frame is outside the recent replay window.";
        return result;
    }
    try {
        auto baseline=detached(*checkpoint.bus,false);
        Cpu baseline_cpu(*baseline);baseline_cpu.state=checkpoint.cpu;
        if(!replay_inputs(history,*baseline,baseline_cpu,target,nullptr,{},{},cancel)||
            !baseline_matches(*baseline,baseline_cpu.state,live,live_cpu)) {
            result.status="Baseline replay did not match paused state. No edit made.";
            return result;
        }
        auto edited=detached(*checkpoint.bus,true);
        Cpu edited_cpu(*edited);edited_cpu.state=checkpoint.cpu;
        CandidateWatch watch;
        watch.address=candidate.address;watch.size=unsigned(before.size());watch.changed=true;
        edited->set_trace(&watch);
        const bool complete=replay_inputs(history,*edited,edited_cpu,target,&watch,before,after,cancel);
        edited->set_trace(nullptr);
        if(!complete||!watch.patched||!watch.read_pc) {
            result.status="Original bytes were not read after an isolated substitution.";
            return result;
        }
        for(int y=0;y<Video::height;++y)for(int x=0;x<Video::width;++x) {
            const size_t i=y*Video::width+x;
            if(edited->video().frame()[i]!=baseline->video().frame()[i])
                ++(bounds.contains(x,y)?result.inside:result.outside);
        }
        if(!result.inside||result.outside>Video::width*Video::height/10) {
            result.status="No localized change to the selected word.";
            return result;
        }
        result.read_pc=watch.read_pc;
        result.cpu=edited_cpu.state;
        result.preview=std::move(edited);
        result.status="Source read and localized change observed. OCR verification required.";
    }catch(const std::exception& e){result.status="Replay stopped: "+std::string(e.what());}
    return result;
}
} // namespace retro
