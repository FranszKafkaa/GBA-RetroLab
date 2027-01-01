#include "retrolab/discovery.hpp"
#include "internal/discovery_detail.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>

namespace retro {
using discovery_detail::is_work_ram_address;

// Cache records are hints; update() only publishes a freshly verified result.
void AutoDiscovery::open(const std::filesystem::path& folder, const Bus& bus) {
    *this = AutoDiscovery{};
    if (folder.empty())
        return;
    uint64_t id = 14695981039346656037ull;
    for (unsigned i = 0; i < bus.rom_size(); ++i)
        id = (id ^ bus.peek(rom_base + i, 1)) * 1099511628211ull;
    file_ = folder / (std::to_string(id) + ".player");
    std::ifstream in(file_);
    Actor a;
    while (cache_.actors.size() < 4 && in >> a.slot >> a.w >> a.h) {
        if (a.slot < 0 || a.slot >= 128)
            break;
        for (auto& p : a.position) {
            if (!(in >> p.address >> p.width >> p.shift) ||
                (p.address && !is_work_ram_address(p.address, p.width)) || p.shift > 16)
                return;
        }
        cache_.actors.push_back(a);
    }
}
void AutoDiscovery::save() const {
    if (file_.empty() || cache_.actors.empty())
        return;
    std::error_code ec;
    std::filesystem::create_directories(file_.parent_path(), ec);
    if (ec)
        return;
    std::ofstream out(file_);
    for (auto& a : cache_.actors) {
        out << a.slot << ' ' << a.w << ' ' << a.h;
        for (auto& p : a.position)
            out << ' ' << p.address << ' ' << p.width << ' ' << p.shift;
        out << '\n';
    }
}
void AutoDiscovery::update(const Bus& bus, const CpuState& state, bool enabled, bool refresh) {
    if (job_.valid()) {
        if (job_.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        auto report = job_.get();
        if (!report.actors.empty()) {
            result = std::move(report);
            for (auto actor : result.actors) {
                if (!actor.position[0].evidence && !actor.position[1].evidence)
                    continue;
                std::erase_if(cache_.actors, [&](auto& old) { return old.slot == actor.slot; });
                cache_.actors.insert(cache_.actors.begin(), actor);
                if (cache_.actors.size() > 4)
                    cache_.actors.resize(4);
            }
            save();
        } else
            result = std::move(report);
    }
    if (!enabled)
        return;
    unsigned keys = (~bus.peek(io_base + 0x130, 2)) & 1023;
    auto frame = bus.video().frames();
    if (frame == last_ || (bus.peek(io_base, 2) & 0x80))
        return;
    if (!refresh && frame < last_ + (keys ? 45 : 120))
        return;
    last_ = frame;
    auto copy = std::make_unique<Bus>(bus);
    copy->set_trace(nullptr);
    copy->set_direct_sound_capture(false);
    copy->set_pcm_capture(false);
    copy->set_pixel_capture(false);
    job_ =
        std::async(std::launch::async, [snapshot = std::move(copy), state, keys, prior = cache_] {
            return discover(*snapshot, state, keys, prior);
        });
}
} // namespace retro
