#pragma once
#include "retrolab/debug.hpp"
#include <future>
#include <filesystem>

namespace retro {
// A RAM location plus the observations that support its interpretation.
// 'shift' is the fixed-point fractional width, and 'evidence' counts successful
// causal probes, not a percentage.
struct Signal {
    uint32_t address{}, width{}, shift{}, reader{}, writer{};
    int evidence{};
};
struct Actor {
    int slot{-1}, second{-1}, w{}, h{};
    int possibleThreat{-1}, interaction{-1};
    Signal position[2], velocity[2], direction, action, health, camera[2];
};
struct Discovery {
    uint64_t frame{};
    std::vector<Actor> actors;
    std::vector<int> moving, stationary;
    Signal directional[2];
    unsigned trials{};
    bool failed{};
};
Discovery discover(const Bus&, const CpuState&, unsigned buttons, const Discovery& prior = {});
PlayerTarget track_actor(const Bus&, std::span<const Video::Sprite>, const Actor&);
// Owns the async job and per-ROM hints; publish only freshly evaluated results.
class AutoDiscovery {
    std::future<Discovery> job_;
    std::filesystem::path file_;
    uint64_t last_{};
    Discovery cache_;

  public:
    Discovery result;
    void open(const std::filesystem::path&, const Bus&);
    void update(const Bus&, const CpuState&, bool enabled = true, bool refresh = false);
    bool running() const {
        return job_.valid();
    }
    void save() const;
};
} // namespace retro
