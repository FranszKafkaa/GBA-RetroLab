#include "retrolab/discovery.hpp"
#include "internal/discovery_detail.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#include <unordered_map>
#include <utility>

namespace retro {
using discovery_detail::is_work_ram_address;
namespace {
constexpr int horizon = 10;
constexpr int reference_frames = 4;
struct Access {
    unsigned read{}, write{};
};
struct Reads : TraceSink {
    std::unordered_map<unsigned, Access> memory;
    void on_access(const AccessEvent& e) override {
        if (e.kind == AccessKind::fetch || e.dma_channel >= 0 || (e.address >> 24) < 2 ||
            (e.address >> 24) > 3)
            return;
        unsigned addr = (e.address >> 24) == 2 ? ewram_base + (e.address & 0x3ffff)
                                               : iwram_base + (e.address & 32767);
        unsigned key = addr * 8 + e.width;
        if (memory.size() >= 32768 && !memory.contains(key))
            return;
        auto& entry = memory[key];
        if (e.kind == AccessKind::read)
            entry.read = e.pc;
        else
            entry.write = e.pc;
    }
};
struct Scene {
    std::array<PlayerTarget, 128> sprites{};
    int scroll[2][5]{};
    explicit Scene(const Bus& bus) {
        auto all = bus.video().sprites();
        for (auto& sprite : all)
            sprites[sprite.id] = locate_player(bus, all, sprite.id);
        unsigned display = bus.peek(io_base, 2);
        for (int n = 0; n < 4; ++n)
            if (display & (256 << n))
                for (int axis = 0; axis < 2; ++axis)
                    scroll[axis][n + 1] = bus.peek(io_base + 16 + n * 4 + axis * 2, 2);
    }
};
int difference(int a, int b) {
    return ((a - b + 256) & 511) - 256;
}
int motion(const Scene& a, const Scene& b, int slot, int axis, int layer = 0) {
    auto& x = a.sprites[slot];
    auto& y = b.sprites[slot];
    int raw = axis ? x.y - y.y : x.x - y.x;
    return raw + difference(a.scroll[axis][layer], b.scroll[axis][layer]);
}
bool present(const Scene& a, const Scene& b, int slot) {
    auto& x = a.sprites[slot];
    auto& y = b.sprites[slot];
    return x.valid() && y.valid() && x.w == y.w && x.h == y.h;
}
struct Trial {
    std::unique_ptr<Bus> storage;
    Bus& bus;
    Cpu cpu;
    explicit Trial(const Bus& base, const CpuState& state, TraceSink* sink = nullptr)
        : storage(std::make_unique<Bus>(base)), bus(*storage), cpu(bus) {
        bus.set_trace(sink);
        bus.set_direct_sound_capture(false);
        bus.set_pcm_capture(false);
        bus.set_pixel_capture(false);
        cpu.state = state;
    }
    void run(unsigned keys, int frames) {
        auto end = bus.video().frames() + frames;
        bus.set_keys(keys);
        while (bus.video().frames() < end)
            cpu.step();
    }
};
struct Sample {
    unsigned keys;
    Scene scene, previous;
    std::vector<uint32_t> values;
    Sample(unsigned keys, const Bus& b, const std::vector<Signal>& vars, const Scene& before)
        : keys(keys), scene(b), previous(before) {
        for (auto& v : vars)
            values.push_back(b.peek(v.address, v.width));
    }
};
int delta(uint32_t v, uint32_t old, unsigned width) {
    return width == 1 ? int8_t(v - old) : width == 2 ? int16_t(v - old) : int32_t(v - old);
}
struct Candidate {
    Signal signal;
    int error, layer;
};
using Samples = std::vector<Sample>;
std::vector<Candidate> candidates(const std::vector<Signal>& vars, const Samples& samples, int slot,
                                  int axis, bool extended, unsigned first, unsigned last) {
    std::vector<Candidate> list;
    auto& ref = samples.front();
    for (unsigned i = first; i < last; ++i) {
        auto v = vars[i];
        if (!v.reader || !v.writer)
            continue;
        bool changed = false;
        for (auto& sample : samples)
            changed |= sample.values[i] != ref.values[i];
        if (!changed)
            continue;
        int best = 100000;
        Candidate pick{};
        for (unsigned shift = 0; shift <= 16; ++shift) {
            // The established formats are ranked separately. Uncommon
            // formats get a fallback budget instead of displacing them.
            if ((shift % 4 != 0) != extended || shift + 7 > v.width * 8)
                continue;
            for (int layer = 0; layer <= 4; ++layer) {
                int error = 0, match = 0;
                for (auto& sample : samples) {
                    if (!present(sample.scene, ref.scene, slot))
                        continue;
                    int pixels = motion(sample.scene, ref.scene, slot, axis, layer);
                    int64_t diff = delta(sample.values[i], ref.values[i], v.width);
                    int mismatch = std::min<int64_t>(100, std::abs((diff >> shift) - pixels));
                    error += mismatch;
                    if (std::abs(pixels) >= 2 && mismatch <= 10 && diff * pixels > 0)
                        ++match;
                }
                if (!match || error > int(samples.size()) * 4)
                    continue;
                // Prefer coordinates near the projected object, allowing for
                // different anchors, camera wrap and subpixel representations.
                auto& object = ref.scene.sprites[slot];
                int expected = (axis ? object.y : object.x) + ref.scene.scroll[axis][layer];
                int distance = std::abs(int(int8_t((ref.values[i] >> shift) - expected)));
                error += std::min(18, distance / 2) + (shift ? 2 : 0);
                if (error >= best)
                    continue;
                best = error;
                pick = {v, error, layer};
                pick.signal.shift = shift;
            }
        }
        if (best < 100000)
            list.push_back(pick);
    }
    std::stable_sort(list.begin(), list.end(), [](auto& a, auto& b) { return a.error < b.error; });
    if (list.size() > 10)
        list.resize(10);
    return list;
}
// Only detached machines are perturbed. A matching final value alone is
// insufficient: the rendered object must move by the injected displacement.
int probe(const Bus& base, const CpuState& state, const Scene& ref, int slot, int axis,
          const Candidate& pick) {
    int passes = 0;
    for (int amount : {-7, 5}) {
        try {
            auto v = pick.signal;
            Trial test(base, state);
            auto value = base.peek(v.address, v.width);
            test.bus.patch_ram(v.address, v.width, value + amount * (1 << v.shift));
            test.run(0, 4);
            Scene moved(test.bus);
            if (!present(moved, ref, slot))
                continue;
            // A camera may follow the player immediately. Test the same
            // displacement in screen and world space, rejecting a pure pan.
            bool shifted = false;
            for (int layer = 0; layer <= 4; ++layer) {
                if (std::abs(motion(moved, ref, slot, axis, layer) - amount) > 1)
                    continue;
                // An axis is verified only if the matching perturbation
                // leaves the perpendicular world coordinate unchanged.
                // Use the same camera layer for both measurements.
                if (std::abs(motion(moved, ref, slot, 1 - axis, layer)) > 1)
                    continue;
                if (std::abs(motion(moved, ref, slot, axis)) < 2) {
                    bool relative = false;
                    for (int n = 0; n < 128; ++n)
                        if (n != slot && present(moved, ref, n) &&
                            std::abs(motion(moved, ref, n, axis) + amount) <= 1)
                            relative = true;
                    if (!relative)
                        continue;
                }
                shifted = true;
            }
            if (!shifted)
                continue;
            ++passes;
        } catch (const std::runtime_error&) { /* invalid state in this fork */
        }
    }
    return passes;
}
// Additional hypotheses only. Do not promote correlations to tested addresses.
void related(Actor& actor, const Bus& base, const Samples& samples,
             const std::vector<Signal>& vars) {
    auto anchor = actor.position[0].address ? actor.position[0].address : actor.position[1].address;
    unsigned best[7]{};
    auto keep = [&](Signal& dest, unsigned category, const Signal& v, unsigned score) {
        if (score <= best[category])
            return;
        best[category] = score;
        dest = v;
    };
    unsigned id = actor.slot;
    // Compare contact and non-contact outcomes from the same snapshot.
    // A nearby object responding to A/B can also be an interactable item.
    std::vector<int> contacts;
    for (auto& sample : samples) {
        int touch = -1;
        auto a = sample.scene.sprites[id];
        if (a.valid()) {
            if (actor.second >= 0)
                a.h += sample.scene.sprites[actor.second].h;
            for (auto b : sample.scene.sprites) {
                if (!b.valid() || b.slot == actor.slot || b.slot == actor.second)
                    continue;
                int dx = std::max(a.x - b.x - b.w, b.x - a.x - a.w);
                int dy = std::max(a.y - b.y - b.h, b.y - a.y - a.h);
                if (dx < 0 && dy < 0)
                    touch = b.slot;
                if (dx <= 8 && dy <= 8 && (sample.keys == 1 || sample.keys == 2) &&
                    present(sample.scene, samples.front().scene, b.slot) &&
                    (motion(sample.scene, samples.front().scene, b.slot, 0) ||
                     motion(sample.scene, samples.front().scene, b.slot, 1)))
                    actor.interaction = b.slot;
            }
        }
        contacts.push_back(touch);
    }
    for (unsigned i = 0; i < vars.size(); ++i) {
        const auto& v = vars[i];
        if (!v.reader || !v.writer || v.address == actor.position[0].address ||
            v.address == actor.position[1].address)
            continue;
        auto distance = unsigned(std::abs(int(anchor) - int(v.address)));
        int zero = samples[0].values[i];
        for (int axis = 0; axis < 2; ++axis) {
            for (int layer = 1; layer <= 4; ++layer) {
                int matches = 0;
                for (auto& s : samples) {
                    int d = difference(s.scene.scroll[axis][layer],
                                       samples[0].scene.scroll[axis][layer]);
                    if (!d)
                        continue;
                    int diff = delta(s.values[i], zero, v.width);
                    if (std::abs(int64_t(diff) - d) <= 2 && diff != 0 &&
                        std::abs(difference(s.values[i] & 511, s.scene.scroll[axis][layer])) <= 3)
                        ++matches;
                }
                if (matches >= 2)
                    keep(actor.camera[axis], axis, v, 100 * matches + (v.width == 2 ? 1 : 0));
            }
        }
        if (distance > 256)
            continue;
        unsigned locality = 257 - distance;
        int left = 0, right = 0;
        for (auto& s : samples) {
            if (s.keys == 16)
                right = s.values[i];
            if (s.keys == 32)
                left = s.values[i];
            if ((s.keys == 1 || s.keys == 2) && s.values[i] != unsigned(zero) && s.values[i] < 64 &&
                unsigned(zero) < 64 && v.width <= 2)
                keep(actor.action, 5, v, locality);
        }
        if (left != right && unsigned(left) <= 1 && unsigned(right) <= 1)
            keep(actor.direction, 4, v, locality);
        auto original = base.peek(v.address, v.width);
        if (original > 1 && original <= 99 && v.width <= 2 && left == right) {
            int threat = -1;
            bool control = false, consistent = true;
            for (unsigned j = 0; j < samples.size(); ++j) {
                unsigned value = samples[j].values[i];
                if (contacts[j] < 0 && value == original)
                    control = true;
                else if (contacts[j] >= 0 && value + 1 == original &&
                         (threat < 0 || threat == contacts[j]))
                    threat = contacts[j];
                else
                    consistent = false;
            }
            if (consistent && control && threat >= 0 && locality > best[6]) {
                keep(actor.health, 6, v, locality);
                actor.possibleThreat = threat;
            }
        }
        for (int axis = 0; axis < 2; ++axis) {
            for (unsigned shift = 0; shift <= 16; ++shift) {
                if (shift + 4 > 8 * v.width)
                    continue;
                int match = 0, error = 0, low = 100, high = -100;
                for (const auto& s : samples) {
                    if (!present(s.scene, s.previous, id))
                        continue;
                    int d = motion(s.scene, s.previous, id, axis);
                    int speed = delta(s.values[i], 0, v.width) >> shift;
                    if (std::abs(int64_t(speed) - d) > 1) {
                        ++error;
                        continue;
                    }
                    low = std::min(low, d);
                    high = std::max(high, d);
                    if (speed && d && (speed > 0) == (d > 0))
                        ++match;
                }
                if (match >= 2 && !error && high - low >= 2) {
                    auto speed = v;
                    speed.shift = shift;
                    keep(actor.velocity[axis], 2 + axis, speed, match * 300 + locality);
                }
            }
        }
    }
}
std::vector<int> rank_objects(const Scene& start, const Samples& samples, Discovery& out) {
    auto& ref = samples.front().scene;
    std::vector<std::pair<int, int>> scores;
    for (int id = 0; id < 128; ++id) {
        if (!present(start, ref, id))
            continue;
        int score = 0;
        for (auto& sample : samples) {
            if (!present(sample.scene, ref, id))
                continue;
            int dx = motion(sample.scene, ref, id, 0), dy = motion(sample.scene, ref, id, 1);
            if (std::abs(dx) > 48 || std::abs(dy) > 80)
                continue;
            int xdir = bool(sample.keys & 16) - bool(sample.keys & 32);
            int ydir = bool(sample.keys & 128) - bool(sample.keys & 64);
            if (xdir * dx > 0)
                score += 5;
            if (xdir && !dx) {
                for (int layer = 1; layer <= 4; ++layer)
                    if (xdir * motion(sample.scene, ref, id, 0, layer) > 0) {
                        score += 1;
                        break;
                    }
            }
            if (ydir * dy > 0)
                score += 5;
            if ((sample.keys & 3) && std::abs(dy) > 2)
                score += 4;
            if (std::abs(dx) + std::abs(dy) >= 2)
                score += 1;
        }
        if (score >= 3)
            scores.emplace_back(-score, id);
        else if (motion(ref, start, id, 0) || motion(ref, start, id, 1))
            out.moving.push_back(id);
        else
            out.stationary.push_back(id);
    }
    std::sort(scores.begin(), scores.end());
    std::vector<int> result;
    for (auto [score, id] : scores)
        result.push_back(id);
    return result;
}
// Inputs are replayed from the same machine snapshot; the first sample is neutral.
struct Experiments {
    Scene reference;
    std::vector<Signal> variables;
    Samples samples;
    unsigned primary_count{};
};
Experiments collect_experiments(const Bus& base, const CpuState& state, unsigned buttons) {
    Reads trace;
    Trial neutral(base, state, &trace);
    neutral.run(0, reference_frames);
    Scene reference(neutral.bus);
    neutral.run(0, horizon - reference_frames - 1);
    Scene beforeNeutral(neutral.bus);
    neutral.run(0, 1);
    Trial active(base, state, &trace);
    unsigned pressed = buttons ? buttons : 17;
    active.run(pressed, horizon - 1);
    Scene beforeActive(active.bus);
    active.run(pressed, 1);
    std::vector<Signal> variables;
    std::set<unsigned> primary_keys;
    for (auto [key, access] : trace.memory)
        if (access.read && access.write) {
            variables.push_back({key / 8, key % 8, 0, access.read, access.write});
            primary_keys.insert(key);
        }
    auto by_address = [](const auto& left, const auto& right) {
        return left.address < right.address;
    };
    std::sort(variables.begin(), variables.end(), by_address);
    const unsigned primary_count = variables.size();

    // Keep completed machines until alternate inputs contribute their
    // addresses. Some games only write a coordinate on its own direction.
    struct InputTrial {
        unsigned keys;
        std::unique_ptr<Trial> experiment;
        Scene before;
    };
    std::vector<InputTrial> alternate;
    for (unsigned keys : {16, 32, 64, 128, 1, 2})
        if (keys != buttons) {
            auto experiment = std::make_unique<Trial>(base, state, &trace);
            experiment->run(keys, horizon - 1);
            Scene before(experiment->bus);
            experiment->run(keys, 1);
            alternate.push_back({keys, std::move(experiment), std::move(before)});
        }
    // Separate fallback candidates preserve the established ranking and
    // read/write PCs of neutral and active trials.
    for (auto [key, access] : trace.memory)
        if (access.read && access.write && !primary_keys.contains(key))
            variables.push_back({key / 8, key % 8, 0, access.read, access.write});
    std::sort(variables.begin() + primary_count, variables.end(), by_address);
    Samples samples;
    samples.emplace_back(0, neutral.bus, variables, beforeNeutral);
    samples.emplace_back(pressed, active.bus, variables, beforeActive);
    for (const auto& trial : alternate)
        samples.emplace_back(trial.keys, trial.experiment->bus, variables, trial.before);
    return {std::move(reference), std::move(variables), std::move(samples), primary_count};
}

void find_directional_signals(const std::vector<Signal>& variables, const Samples& samples,
                              Discovery& out) {
    // In scenes without a visible OBJ, still report RAM responding
    // symmetrically to opposite directions. Exclude raw button mirrors.
    for (int axis = 0; axis < 2; ++axis) {
        auto sample = [&](unsigned key) -> const auto& {
            return std::find_if(samples.begin(), samples.end(),
                                [&](auto& s) { return s.keys == key; })
                ->values;
        };
        auto& plus = sample(axis ? 128 : 16);
        auto& minus = sample(axis ? 64 : 32);
        int best = 100;
        for (unsigned i = 0; i < variables.size(); ++i) {
            auto signal = variables[i];
            auto baseline = samples[0].values[i];
            int64_t positive_delta = delta(plus[i], baseline, signal.width),
                    negative_delta = delta(minus[i], baseline, signal.width);
            if (positive_delta <= 0 || negative_delta >= 0 || positive_delta > 96 * 65536 ||
                std::abs(positive_delta + negative_delta) > positive_delta / 3)
                continue;
            for (unsigned shift = 0; shift <= 16; ++shift) {
                if (shift + 7 > 8 * signal.width || (positive_delta >> shift) < 1 ||
                    (positive_delta >> shift) > 96)
                    continue;
                int cost =
                    std::abs(int(positive_delta >> shift) - horizon) + (baseline == 0 ? 10 : 0);
                if (cost < best) {
                    best = cost;
                    signal.shift = shift;
                    out.directional[axis] = signal;
                }
            }
        }
    }
}

std::vector<int> prioritize_sprites(const Bus& base, const Scene& start, const Samples& samples,
                                    const Discovery& prior, Discovery& out) {
    auto sprite_ids = rank_objects(start, samples, out);
    for (auto& known : prior.actors) {
        if (std::find(sprite_ids.begin(), sprite_ids.end(), known.slot) == sprite_ids.end() ||
            !track_actor(base, base.video().sprites(), known).valid())
            continue;
        std::erase(sprite_ids, known.slot);
        sprite_ids.insert(sprite_ids.begin(), known.slot);
    }
    // Try the upper half of a composite sprite before its lower half.
    std::stable_partition(sprite_ids.begin(), sprite_ids.end(), [&](int id) {
        auto sprite = start.sprites[id];
        for (auto other : start.sprites)
            if (other.valid() && other.x == sprite.x && other.y + other.h == sprite.y &&
                sprite.w == other.w)
                return false;
        return true;
    });
    return sprite_ids;
}

int find_companion(const Scene& start, const Samples& samples, const std::vector<int>& sprite_ids,
                   const std::set<int>& paired, int id) {
    const auto& primary = start.sprites[id];
    for (int other : sprite_ids)
        if (other != id && !paired.contains(other)) {
            auto secondary = start.sprites[other];
            if (primary.x != secondary.x || primary.y + primary.h != secondary.y ||
                primary.w != secondary.w)
                continue;
            bool together = true;
            for (auto& sample : samples) {
                auto top = sample.scene.sprites[id], bottom = sample.scene.sprites[other];
                if (top.valid() && bottom.valid() &&
                    (top.x != bottom.x || top.y + top.h != bottom.y))
                    together = false;
            }
            if (together) {
                return other;
            }
        }
    return -1;
}

void prioritize_cached_addresses(const Discovery& prior, int id, int axis,
                                 std::span<const Signal> variables,
                                 std::vector<Candidate>& ranked) {
    for (auto& old : prior.actors)
        if (old.slot == id) {
            auto cached = old.position[axis];
            if (!cached.address || cached.shift > 16)
                continue;
            auto current = std::find_if(variables.begin(), variables.end(), [&](auto& s) {
                return s.address == cached.address && s.width == cached.width;
            });
            if (current == variables.end())
                continue;
            cached.reader = current->reader;
            cached.writer = current->writer;
            std::erase_if(ranked, [&](auto& candidate) {
                return candidate.signal.address == cached.address &&
                       candidate.signal.width == cached.width &&
                       candidate.signal.shift == cached.shift;
            });
            ranked.insert(ranked.begin(), {cached, 0, 0});
        }
}

void verify_candidates(const Bus& base, const CpuState& state, const Scene& reference, int id,
                       int axis, const std::vector<Candidate>& rows, unsigned& remaining,
                       unsigned& trial_count, Signal& position) {
    for (const auto& row : rows) {
        if (!remaining || !is_work_ram_address(row.signal.address, row.signal.width))
            break;
        --remaining;
        ++trial_count;
        int passes = probe(base, state, reference, id, axis, row);
        if (passes > position.evidence) {
            position = row.signal;
            position.evidence = passes;
        }
        if (passes == 2)
            break;
    }
}

} // namespace
Discovery discover(const Bus& base, const CpuState& state, unsigned buttons,
                   const Discovery& prior) {
    Discovery out;
    out.frame = base.video().frames();
    Scene start(base);

    try {
        const auto [reference, variables, samples, primary_count] =
            collect_experiments(base, state, buttons);
        find_directional_signals(variables, samples, out);
        const auto sprite_ids = prioritize_sprites(base, start, samples, prior, out);

        std::set<int> paired;
        unsigned remaining_common = 24;
        unsigned remaining_fractional = 12;
        unsigned remaining_alternate = 12;
        for (int id : sprite_ids) {
            if (paired.contains(id))
                continue;

            const auto& sprite = start.sprites[id];
            Actor actor;
            actor.slot = id;
            actor.w = sprite.w;
            actor.h = sprite.h;
            actor.second = find_companion(start, samples, sprite_ids, paired, id);
            if (actor.second >= 0)
                paired.insert(actor.second);

            for (int axis = 0; axis < 2; ++axis) {
                auto& position = actor.position[axis];
                auto ranked = candidates(variables, samples, id, axis, false, 0, primary_count);
                prioritize_cached_addresses(prior, id, axis,
                                             std::span(variables).first(primary_count), ranked);
                verify_candidates(base, state, reference, id, axis, ranked, remaining_common,
                                  out.trials, position);

                // Preserve the original budget for common fractional formats;
                // uncommon scales only use the separate retry budget.
                if (position.evidence < 2 && remaining_fractional) {
                    const auto fractional =
                        candidates(variables, samples, id, axis, true, 0, primary_count);
                    verify_candidates(base, state, reference, id, axis, fractional,
                                      remaining_fractional, out.trials, position);
                }
                // Alternate-input-only addresses receive their own bounded
                // retry budget and cannot displace a confirmed position.
                for (bool fractional : {false, true}) {
                    if (position.evidence == 2 || !remaining_alternate)
                        break;
                    const auto alternate = candidates(variables, samples, id, axis, fractional,
                                                      primary_count, variables.size());
                    verify_candidates(base, state, reference, id, axis, alternate,
                                      remaining_alternate, out.trials, position);
                }
            }

            if (actor.position[0].address || actor.position[1].address) {
                related(actor, base, samples, variables);
                out.actors.push_back(actor);
                paired.insert(id);
            }
            if (!remaining_common || out.actors.size() >= 4)
                break;
        }
    } catch (const std::runtime_error&) {
        out.failed = true;
    }
    return out;
}
PlayerTarget track_actor(const Bus& bus, std::span<const Video::Sprite> sprites,
                         const Actor& actor) {
    auto target = locate_player(bus, sprites, actor.slot);
    if (!target.valid() || target.w != actor.w || target.h != actor.h)
        return {};
    auto second = locate_player(bus, sprites, actor.second);
    if (second.valid() && second.x == target.x && second.y == target.y + target.h) {
        target.second = second.slot;
        target.h += second.h;
    }
    return target;
}

} // namespace retro
