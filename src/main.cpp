#include "retrolab/core.hpp"
#include "internal/mod_cli.hpp"
#include <charconv>
#include <fstream>
#include <iostream>
#include <string_view>
using namespace retro;
namespace {
struct ConsoleTrace final : TraceSink {
    std::vector<AccessEvent> pending;
    void on_access(const AccessEvent& event) override {
        if (event.kind != AccessKind::fetch)
            pending.push_back(event);
    }
    void flush() {
        for (const auto& event : pending) {
            std::cout << "  [" << (event.kind == AccessKind::read ? "READ " : "WRITE") << "] "
                      << hex(event.address) << " value=" << hex(event.value)
                      << " width=" << unsigned(event.width) << " cycle=" << event.cycle
                      << (event.dma_channel < 0 ? "" : " DMA" + std::to_string(event.dma_channel))
                      << " pc=" << hex(event.pc) << '\n';
        }
        pending.clear();
    }
};
std::vector<uint8_t> load_rom_file(const char* path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in)
        throw std::runtime_error("Cannot open ROM");
    auto size = in.tellg();
    if (size < 0 || size > 32 * 1024 * 1024)
        throw std::runtime_error("Invalid ROM size");
    std::vector<uint8_t> data(static_cast<size_t>(size));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size())))
        throw std::runtime_error("Cannot read ROM");
    return data;
}
int run_cpu(std::vector<uint8_t> data, uint64_t steps, bool demo, const char* vectors = nullptr) {
    ConsoleTrace trace;
    Bus bus(std::move(data), &trace);
    Cpu cpu(bus);
    if (vectors)
        bus.map_vectors(load_rom_file(vectors));
    for (uint64_t i = 0; i < steps; ++i) {
        auto step = cpu.step();
        std::cout << hex(step.address) << "  " << disassemble(step.insn) << '\n';
        trace.flush();
        if (!step.executed)
            std::cout << "  [SKIPPED: condition false]\n";
    }
    for (unsigned i = 0; i < 16; ++i)
        std::cout << "R" << i << " = " << hex(cpu.state.r[i]) << '\n';
    std::cout << "CPSR = " << hex(cpu.state.cpsr) << "\nInstructions: " << cpu.state.instructions
              << "\nCycles: " << bus.cycles() << '\n';
    if (demo) {
        auto ok =
            bus.peek(ewram_base, 4) == 0x12345678 && cpu.state.r[3] == 30 && cpu.state.r[4] == 1;
        std::cout << "Demo: " << (ok ? "PASS" : "FAIL") << '\n';
        return ok ? 0 : 1;
    }
    return 0;
}
int print_rom_header(const char* path) {
    auto bytes = load_rom_file(path);
    auto header = inspect_header(bytes);
    std::cout << "Title: " << header.title << "\nGame code: " << header.game_code
              << "\nMaker: " << header.maker_code << "\nVersion: " << unsigned(header.version)
              << "\nROM bytes: " << bytes.size()
              << "\nFixed byte: " << (header.fixed_byte == 0x96 ? "OK" : "INVALID")
              << "\nHeader checksum: "
              << (header.checksum == header.expected_checksum ? "OK" : "INVALID") << '\n';
    return 0;
}

} // namespace
int main(int argc, char** argv) {
    try {
        if(argc>=2&&std::string_view(argv[1])=="mod") {
            if(auto preview=run_mod_command(argc,argv))
                return run_cpu(std::move(preview->image),preview->steps,false);
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "demo")
            return run_cpu(demo_rom(), 9, true);
        if (argc == 3 && std::string_view(argv[1]) == "inspect") {
            return print_rom_header(argv[2]);
        }
        if ((argc == 5 || (argc == 7 && std::string_view(argv[5]) == "--vectors")) &&
            std::string_view(argv[1]) == "run" && std::string_view(argv[3]) == "--steps") {
            uint64_t steps = 0;
            std::string_view arg(argv[4]);
            auto [p, ec] = std::from_chars(arg.data(), arg.data() + arg.size(), steps);
            if (ec != std::errc{} || p != arg.data() + arg.size() || steps == 0 || steps > 1000000)
                throw std::runtime_error("Steps must be 1..1000000");
            return run_cpu(load_rom_file(argv[2]), steps, false, argc == 7 ? argv[6] : nullptr);
        }
        std::cerr << "Usage: retrolab demo | inspect FILE.gba | run FILE.gba --steps N [--vectors "
                     "FILE] | mod ...\n";
        return 2;
    } catch (const std::exception& event) {
        std::cerr << "Stopped: " << event.what() << '\n';
        return 1;
    }
}
