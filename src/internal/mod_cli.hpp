#pragma once
#include <cstdint>
#include <optional>
#include <vector>

namespace retro {
struct ModPreviewRequest {
    std::vector<uint8_t> image;
    uint64_t steps{};
};
// Returns a detached ROM for preview, or no request after a successful
// file operation. Invalid arguments and I/O errors throw.
std::optional<ModPreviewRequest> run_mod_command(int argc,char** argv);
} // namespace retro
