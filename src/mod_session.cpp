#include "retrolab/mod.hpp"
#include <algorithm>
#include <numeric>
#include <stdexcept>

namespace retro {
namespace {
std::vector<uint8_t> validated(std::vector<uint8_t> original) {
    if(original.empty()||original.size()>mod_rom_limit)throw std::runtime_error("Invalid ROM size");
    return original;
}
}
ModSession::ModSession(std::vector<uint8_t> original,std::size_t limit):
    original_(validated(std::move(original))),image_(original_),
    history_limit_(std::clamp(limit,std::size_t(1),std::size_t(128))) {}
std::size_t ModSession::changed_bytes()const {
    std::size_t count=0;
    for(std::size_t i=0;i<image_.size();++i)count+=image_[i]!=original_[i];
    return count;
}
bool ModSession::commit(std::size_t offset,std::span<const uint8_t> bytes) {
    if(offset>image_.size()||bytes.size()>image_.size()-offset)
        throw std::runtime_error("Edit outside ROM");
    auto current=std::span<const uint8_t>(image_).subspan(offset,bytes.size());
    if(std::equal(bytes.begin(),bytes.end(),current.begin()))return false;
    Change change{offset,{current.begin(),current.end()},{bytes.begin(),bytes.end()}};
    history_.reserve(history_.size()+1);
    history_.erase(history_.begin()+cursor_,history_.end());
    history_.push_back(std::move(change));
    auto& newest=history_.back();
    std::copy(newest.after.begin(),newest.after.end(),image_.begin()+offset);
    std::size_t used=std::accumulate(history_.begin(),history_.end(),std::size_t{},[](auto n,const auto& c){return n+c.size();});
    while(history_.size()>history_limit_||used>memory_limit) {
        used-=history_.front().size();
        history_.erase(history_.begin());
    }
    cursor_=history_.size();
    return true;
}
bool ModSession::edit(std::size_t offset,std::span<const uint8_t> bytes) {
    return commit(offset,bytes);
}
bool ModSession::replace(std::span<const uint8_t> target) {
    if(target.size()!=image_.size())throw std::runtime_error("RetroMod currently requires same-size ROMs");
    auto first=std::mismatch(image_.begin(),image_.end(),target.begin()).first;
    if(first==image_.end())return false;
    auto reverse=std::mismatch(image_.rbegin(),image_.rend(),target.rbegin()).first;
    auto offset=std::size_t(first-image_.begin());
    auto length=std::size_t(reverse.base()-first);
    return commit(offset,target.subspan(offset,length));
}
bool ModSession::import_patch(std::span<const uint8_t> patch) {
    auto target=apply_patch(image_,patch); // validation before any edit
    return replace(target);
}
std::vector<uint8_t> ModSession::export_patch(PatchFormat format)const {
    return create_patch(original_,image_,format);
}
bool ModSession::undo() {
    if(!cursor_)return false;
    const auto& edit=history_[--cursor_];
    std::copy(edit.before.begin(),edit.before.end(),image_.begin()+edit.offset);
    return true;
}
bool ModSession::redo() {
    if(cursor_==history_.size())return false;
    const auto& edit=history_[cursor_++];
    std::copy(edit.after.begin(),edit.after.end(),image_.begin()+edit.offset);
    return true;
}
bool ModSession::reset(){return replace(original_);}
} // namespace retro
