#include "retrolab/discovery.hpp"
#include <iostream>
#include <thread>
using namespace retro;
namespace {
void check(bool ok, const char* why) {
    if (!ok)
        throw std::runtime_error(why);
}
struct Counter : TraceSink {
    unsigned accesses{};
    void on_access(const AccessEvent&) override {
        ++accesses;
    }
};
// Original ARM fixture. Move one pixel per frame and wait for VBlank.
std::vector<uint8_t> cartridge(bool conditional_y = false) {
    std::vector<uint32_t> code{
        0xe1d100b0, 0xe1d320b0, 0xe3100010, 0x02822001, 0xe3100020, 0x02422001, 0xe1c320b0,
        0xe1c420b2, 0xe1d520b0, 0xe3100080, 0x02822001, 0xe3100040, 0x02422001, 0xe1c520b0,
        0xe1c420b0, 0xe1d760b0, 0xe35600a0, 0x2afffffc, 0xe1d760b0, 0xe35600a0, 0x3afffffc};
    if (conditional_y) {
        // A top-down engine stores Y only on up/down input. Neutral and
        // right+A still read Y to draw, but never write it.
        code = {0xe1d100b0, 0xe1d320b0, 0xe3100010, 0x02822001, 0xe3100020,
                0x02422001, 0xe1c320b0, 0xe1c420b2, 0xe1d520b0, 0xe3100080,
                0x02822001, 0x01c520b0, 0xe3100040, 0x02422001, 0x01c520b0,
                0xe1c420b0, 0xe1d760b0, 0xe35600a0, 0x2afffffc, 0xe1d760b0,
                0xe35600a0, 0x3afffffc};
    }
    code.push_back(0xea000000 | ((-unsigned(code.size()) - 2) & 0xffffff));
    std::vector<uint8_t> bytes;
    for (auto word : code)
        for (int n = 0; n < 32; n += 8)
            bytes.push_back(word >> n);
    return bytes;
}
void test(unsigned x, unsigned y, unsigned slot, bool conditional_y = false) {
    Bus b(cartridge(conditional_y));
    Cpu cpu(b);
    auto& r = cpu.state.r;
    r[1] = io_base + 0x130;
    r[3] = x;
    r[4] = oam_base + slot * 8;
    r[5] = y;
    r[7] = io_base + 6;
    b.patch_ram(x, 2, 89);
    b.patch_ram(y, 2, 58);
    check(!b.cycles(), "patch advanced time");
    for (int j = 0; j < 128; ++j)
        b.write(oam_base + j * 8, 2, 512, 0, 0);
    b.write(vram_base + 0x10000, 4, 0x11111111, 0, 0);
    b.write(io_base, 2, 4096, 0, 0);
    while (b.video().frames() < 2)
        cpu.step();
    Counter counter;
    b.set_trace(&counter);
    auto cycles = b.cycles();
    auto report = discover(b, cpu.state, 0);
    check(report.actors.size() == 1, "missing actor");
    auto a = report.actors.front();
    check(a.slot == int(slot) && a.position[0].address == x && a.position[1].address == y,
          "wrong actor");
    for (auto p : a.position)
        check(p.evidence == 2 && p.reader && p.writer, "incomplete evidence");
    check(counter.accesses == 0 && cycles == b.cycles() && b.peek(x, 2) == 89 && b.peek(y, 2) == 58,
          "live state changed");
    if (slot == 9) {
        auto temp = std::filesystem::temp_directory_path() /
                    ("retrolab-" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        check(std::filesystem::create_directory(temp), "test directory");
        AutoDiscovery d;
        for (int pass = 0; pass < 2; ++pass) {
            d.open(temp, b);
            check(d.result.actors.empty(), "unvalidated cache visible");
            d.update(b, cpu.state, true, true);
            while (d.running()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
                d.update(b, cpu.state, false);
            }
            check(!std::filesystem::is_empty(temp) && d.result.actors.size() == 1, "missing cache");
            auto signal = d.result.actors[0].position[0];
            check(signal.address == x && signal.writer && signal.evidence == 2, "cache validation");
        }
        for (auto& file : std::filesystem::directory_iterator(temp))
            if (file.path().extension() == ".player")
                std::filesystem::remove(file);
        std::filesystem::remove(temp);
    }
    b.write(io_base, 2, 0x403, 0, 0);
    report = discover(b, cpu.state, 0, report);
    check(report.actors.empty() && report.directional[0].address == x &&
              report.directional[1].address == y,
          "RAM fallback or stale cache");
}
void fractional_test(unsigned fractionalBits) {
    // Original ARM program using fixed-point work RAM. The display
    // converts each coordinate to integer pixels only at the OAM write.
    const unsigned increment = 1u << fractionalBits;
    const uint32_t add = 0x02822000u | increment;
    const uint32_t sub = 0x02422000u | increment;
    const uint32_t toPixel = 0xe1a06022u | (fractionalBits << 7);
    std::vector<uint32_t> code{
        0xe1d100b0, 0xe1d320b0, 0xe3100010, add,        0xe3100020, sub,        0xe1c320b0, toPixel,
        0xe1c460b2, 0xe1d520b0, 0xe3100080, add,        0xe3100040, sub,        0xe1c520b0, toPixel,
        0xe1c460b0, 0xe1d760b0, 0xe35600a0, 0x2afffffc, 0xe1d760b0, 0xe35600a0, 0x3afffffc};
    code.push_back(0xea000000 | ((-unsigned(code.size()) - 2) & 0xffffff));
    std::vector<uint8_t> bytes;
    for (auto word : code)
        for (int n = 0; n < 32; n += 8)
            bytes.push_back(word >> n);
    Bus b(std::move(bytes));
    Cpu cpu(b);
    const unsigned x = ewram_base + 0x418, y = iwram_base + 0x234, slot = 43;
    auto& r = cpu.state.r;
    r[1] = io_base + 0x130;
    r[3] = x;
    r[4] = oam_base + slot * 8;
    r[5] = y;
    r[7] = io_base + 6;
    b.patch_ram(x, 2, (89u << fractionalBits) + 3);
    b.patch_ram(y, 2, (58u << fractionalBits) + 7);
    for (int j = 0; j < 128; ++j)
        b.write(oam_base + j * 8, 2, 512, 0, 0);
    b.write(vram_base + 0x10000, 4, 0x11111111, 0, 0);
    b.write(io_base, 2, 4096, 0, 0);
    while (b.video().frames() < 2)
        cpu.step();
    auto report = discover(b, cpu.state, 0);
    check(!report.failed && report.actors.size() == 1, "missing fractional actor");
    const auto& actor = report.actors.front();
    check(actor.position[0].address == x && actor.position[1].address == y,
          "wrong fractional position");
    for (const auto& position : actor.position)
        check(position.shift == fractionalBits && position.evidence == 2,
              "incorrect fractional scaling");
}
void coupled_test() {
    // Both displayed coordinates share one RAM value. This is not two
    // independently controllable position axes.
    Bus b(cartridge());
    Cpu cpu(b);
    auto& r = cpu.state.r;
    auto address = ewram_base + 0x100;
    r[1] = io_base + 0x130;
    r[3] = address;
    r[4] = oam_base + 12 * 8;
    r[5] = address;
    r[7] = io_base + 6;
    b.patch_ram(address, 2, 58);
    for (int j = 0; j < 128; ++j)
        b.write(oam_base + j * 8, 2, 512, 0, 0);
    b.write(vram_base + 0x10000, 4, 0x11111111, 0, 0);
    b.write(io_base, 2, 4096, 0, 0);
    while (b.video().frames() < 2)
        cpu.step();
    auto report = discover(b, cpu.state, 0);
    check(!report.failed, "coupled test failed to execute");
    for (const auto& actor : report.actors)
        for (const auto& signal : actor.position)
            check(!signal.evidence, "coupled movement falsely verified an independent axis");
    check(b.peek(address, 2) == 58, "coupled test modified live RAM");
}
} // namespace
int main() {
    test(ewram_base + 0x614, iwram_base + 0x34, 9);
    test(iwram_base + 0x812, ewram_base + 0x1a8, 112);
    test(ewram_base + 0x824, iwram_base + 0x92, 31, true);
    coupled_test();
    fractional_test(5);
    fractional_test(7);
    Bus idle({0xfe, 0xff, 0xff, 0xea});
    Cpu c(idle);
    idle.write(io_base, 2, 0x403, 0, 0);
    idle.advance(280896 * 121);
    AutoDiscovery d;
    d.update(idle, c.state);
    check(d.running(), "background job did not start");
    while (d.running()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        d.update(idle, c.state, false);
    }
    check(!d.result.failed && d.result.frame && d.result.actors.empty() &&
              !d.result.directional[0].address && !d.result.directional[1].address,
          "false positive");
    std::cout << "discovery tests passed\n";
}
