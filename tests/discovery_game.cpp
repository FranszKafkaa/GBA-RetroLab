// Optional integration test. Only the input replay is game-specific.
// No profile, cache, expected slots or RAM addresses are supplied.
#include "retrolab/discovery.hpp"
#include <fstream>
#include <iostream>
using namespace retro;
namespace {
PlayerTarget replay(const Bus& base, const CpuState& state, const Actor& actor, int axis,
                    int pixels) {
    auto b = std::make_unique<Bus>(base);
    b->set_trace(nullptr);
    Cpu c(*b);
    c.state = state;
    b->set_keys(0);
    auto v = actor.position[axis];
    if (pixels)
        b->patch_ram(v.address, v.width, b->peek(v.address, v.width) + pixels * (1 << v.shift));
    while (b->video().frames() < base.video().frames() + 4)
        c.step();
    return track_actor(*b, b->video().sprites(), actor);
}
} // namespace
int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Pass a Super Mario Advance 2 cartridge path\n";
        return 2;
    }
    std::ifstream f(argv[1], std::ios::binary);
    if (!f)
        return 2;
    Bus b(std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), {}));
    Cpu c(b);
    unsigned complete = 0;
    for (int i = 1; i <= 2340; ++i) {
        unsigned jump = i > 180 && (i < 1600 || i > 1760) && i % 90 < 5;
        unsigned move = i > 1130 && i < 1590 ? 16 : i >= 1620 && i < 1750 ? 32 : i > 1910 ? 16 : 0;
        b.set_keys(move | jump);
        while (b.video().frames() < unsigned(i))
            c.step();
        if (i != 1980 && i != 2050 && i != 2250 && i != 2340)
            continue;
        auto cycles = b.cycles();
        auto report = discover(b, c.state, move | jump);
        if (report.failed || report.actors.empty())
            return 1;
        auto& a = report.actors.front();
        std::cout << "Frame " << i << " OBJ " << a.slot << " + " << a.second;
        bool both = true;
        for (auto v : a.position) {
            std::cout << "  " << hex(v.address) << " " << v.evidence << "/2 writer "
                      << hex(v.writer);
            if (!v.address || !v.writer || !v.reader || !v.evidence)
                return 1;
            both &= v.evidence == 2;
        }
        std::cout << std::endl;
        complete += both;
        // Independently check a third displacement in screen space.
        if (i == 1980) {
            auto ref = replay(b, c.state, a, 0, 0);
            for (int axis = 0; axis < 2; ++axis) {
                auto p = replay(b, c.state, a, axis, -11);
                int dx = p.x - ref.x, dy = p.y - ref.y;
                std::cout << "  independent shift " << dx << ", " << dy << std::endl;
                if (!ref.valid() || !p.valid() || dx != (axis ? 0 : -11) || dy != (axis ? -11 : 0))
                    return 1;
            }
        }
        if (b.cycles() != cycles)
            return 1;
    }
    return complete >= 3 ? 0 : 1;
}
