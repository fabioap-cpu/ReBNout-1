#pragma once
#include <cstdint>
#include <span>
#include <vector>

namespace gpu::remaster::hud {

// The host supplies a content key, never a texture address. The game still
// builds every quad, rotates both needles and clips the live boost fill.
struct Atlas {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> bgra;
};

std::vector<uint8_t> halfSize(std::span<const uint8_t> input, uint32_t width, uint32_t height);
bool known(uint64_t key, uint32_t width, uint32_t height);
bool rasterize(uint64_t key, uint32_t width, uint32_t height,
               std::span<const uint8_t> blocks, Atlas& atlas);

} // namespace gpu::remaster::hud
