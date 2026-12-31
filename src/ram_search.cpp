#include "retrolab/debug.hpp"
#include <algorithm>

namespace retro {
int64_t RamSearch::number(uint32_t value) const {
    if (!signedValues)
        return value;
    if (width == 1)
        return int8_t(value);
    if (width == 2)
        return int16_t(value);
    return int32_t(value);
}
void RamSearch::snapshot(const Bus& bus, PlayerTarget target) {
    target_ = target;
    for (unsigned n = 0; n < 8; ++n)
        scroll_[n] = bus.peek(io_base + 16 + 2 * n, 2);
}
void RamSearch::begin(const Bus& bus, PlayerTarget target) {
    if (width != 1 && width != 2 && width != 4)
        throw std::invalid_argument("RAM width");
    rows.clear();
    rows.reserve((256 + 32) * 1024 / width);
    for (auto base : {ewram_base, iwram_base}) {
        auto end = base + (base == ewram_base ? 0x40000 : 0x8000);
        for (auto address = base; address < end; address += width) {
            auto value = bus.peek(address, width);
            rows.push_back({address, value, value});
        }
    }
    snapshot(bus, target);
    started_ = true;
}
bool RamSearch::narrow(const Bus& bus, PlayerTarget target, Filter filter) {
    if (!started_)
        return false;
    bool follows_screen_axis = filter == Filter::followX || filter == Filter::followY;
    std::array<int, 5> motion_hypotheses{};
    if (follows_screen_axis) {
        if (!target.valid() || target.slot != target_.slot)
            return false;
        unsigned axis = filter == Filter::followY;
        motion_hypotheses[0] = axis ? target.y - target_.y : target.x - target_.x;
        // Screen coordinates and each enabled text layer are separate hypotheses.
        unsigned display = bus.peek(io_base, 2);
        for (unsigned bg = 0; bg < 4; ++bg) {
            if (!(display & (256 << bg)))
                continue;
            unsigned n = bg * 2 + axis;
            int delta = int(bus.peek(io_base + 16 + 2 * n, 2)) - int(scroll_[n]);
            motion_hypotheses[1 + bg] = motion_hypotheses[0] + ((delta + 256) & 511) - 256;
        }
        if (std::all_of(motion_hypotheses.begin(), motion_hypotheses.end(),
                        [](int d) { return d == 0; }))
            return false;
    }
    size_t remaining = 0;
    for (auto row : rows) {
        auto value = bus.peek(row.address, width);
        auto delta = number(value) - number(row.sample);
        bool keep = false;
        switch (filter) {
        case Filter::changed:
            keep = delta != 0;
            break;
        case Filter::same:
            keep = delta == 0;
            break;
        case Filter::up:
            keep = delta > 0;
            break;
        case Filter::down:
            keep = delta < 0;
            break;
        case Filter::followX:
        case Filter::followY:
            for (int d : motion_hypotheses)
                if (d && delta && delta >= d - 2 && delta <= d + 2 && ((d > 0) == (delta > 0)))
                    keep = true;
            break;
        }
        if (keep)
            rows[remaining++] = {row.address, row.sample, value};
    }
    rows.resize(remaining);
    snapshot(bus, target);
    return true;
}
} // namespace retro
