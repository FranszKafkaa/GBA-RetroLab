// Optional regression using the user's local Super Mario Advance 2 ROM.
// No ROM, save file, screenshot or game asset is included in the repository.
#include "retrolab/core.hpp"
#include <fstream>
#include <iostream>

using namespace retro;

namespace {
struct SaveWrites : TraceSink {
    unsigned commands{};
    void on_access(const AccessEvent& e) override {
        // EEPROM write command lengths for 512 B and 8 KiB chips.
        if (e.kind == AccessKind::write && e.dma_channel < 0 &&
            e.address == io_base + 0xdc && e.width == 4 &&
            (e.value & 0x80000000u) &&
            ((e.value & 0xffff) == 73 || (e.value & 0xffff) == 81))
            ++commands;
    }
};

void check(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Pass a Super Mario Advance 2 cartridge path\n";
        return 2;
    }
    std::ifstream input(argv[1], std::ios::binary);
    if (!input)
        return 2;
    SaveWrites observer;
    Bus bus(std::vector<uint8_t>((std::istreambuf_iterator<char>(input)), {}), &observer);
    Cpu cpu(bus);
    auto step_frames = [&](unsigned frames, unsigned keys) {
        while (frames--) {
            bus.set_keys(keys);
            auto target = bus.video().frames() + 1;
            auto start = cpu.state.instructions;
            while (bus.video().frames() < target) {
                check(cpu.state.instructions - start < 2000000, "Video frame stalled");
                cpu.step();
            }
        }
    };
    try {
        for (unsigned i = 1; i <= 2340; ++i) {
            unsigned jump = i > 180 && (i < 1600 || i > 1760) && i % 90 < 5;
            unsigned move = i > 1130 && i < 1590 ? 16
                            : i >= 1620 && i < 1750 ? 32 : i > 1910 ? 16 : 0;
            step_frames(1, move | jump);
        }
        // Open Pause, select Save & Continue and confirm.
        auto gameplay = bus.video().frame();
        step_frames(1, 8);
        step_frames(30, 0);
        auto pause = bus.video().frame();
        check(pause != gameplay, "Pause menu did not open");
        auto initial_writes = observer.commands;
        step_frames(1, 128);
        step_frames(5, 0);
        step_frames(1, 1);
        step_frames(60, 0);
        step_frames(8, 1);
        step_frames(90, 0);
        check(observer.commands > initial_writes, "Save & Continue did not write EEPROM");
        check(bus.video().frame() != pause, "Save & Continue did not resume gameplay");
        std::cout << "Save & Continue passed at frame " << bus.video().frames() << '\n';

        // Save & Quit must also return to the world map.
        step_frames(5, 8);
        step_frames(30, 0);
        step_frames(5, 128);
        step_frames(5, 0);
        step_frames(5, 128);
        step_frames(5, 0);
        auto quit_menu = bus.video().frame();
        auto before_quit = observer.commands;
        step_frames(8, 1);
        step_frames(180, 0);
        check(observer.commands > before_quit, "Save & Quit did not write EEPROM");
        check(bus.video().frame() != quit_menu, "Save & Quit did not leave the pause menu");
        std::cout << "Save & Quit passed at frame " << bus.video().frames() << '\n';
    } catch (const std::exception& e) {
        std::cerr << e.what() << " at frame " << bus.video().frames()
                  << " PC " << hex(cpu.state.r[15]) << '\n';
        return 1;
    }
}
