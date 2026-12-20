#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gpu::remaster {

// The renderer consumes this contract. The track adapter below is the
// only place that reads a title-specific texture dictionary.
enum class Surface : uint8_t {
#define BO2_MATERIAL(name, id, roughness, f0, emission) name = id,
#include "gpu/burnout/remaster/Surfaces.def"
#undef BO2_MATERIAL
    Count
};
struct Material {
    Surface surface = Surface::Unknown;
    float roughness = 0.80f;
    float specular = 0.04f;
    float emission = 0.0f;
};

constexpr Material properties(Surface surface) {
    switch (surface) {
#define BO2_MATERIAL(name, id, roughness, f0, emission) \
    case Surface::name: return {surface, float(roughness), float(f0), float(emission)};
#include "gpu/burnout/remaster/Surfaces.def"
#undef BO2_MATERIAL
    default: return {};
    }
}

struct TextureRecord {
    uint32_t width, height;
    Material material;
};

struct StreetLamp {
    std::array<float,3> location;
    std::array<float,3> colour;
    float extent;
    float intensity;
};
using StreetLamps = std::vector<StreetLamp>;
struct StreetDirectory;
constexpr uint32_t worldSectorSize = 0x3c000;

struct TrackLibrary {
    std::shared_ptr<StreetDirectory> streetDirectory;
    std::shared_ptr<const StreetLamps> streetLights() const;
    std::unordered_map<uint32_t, TextureRecord> textures;
    float night = 0, dusk = 0;
    Material lookup(uint32_t image, uint32_t width, uint32_t height) const;
};

Material classify(std::string_view name);
TrackLibrary decodeTrack(std::span<const std::byte> bytes, uint32_t base);
void observeTrackRead(std::string_view path, uint32_t base, const void* data, size_t length);
void observeWorldRead(std::string_view path, uint64_t offset, const void* data, size_t length);
std::shared_ptr<const TrackLibrary> currentTrack();

} // namespace gpu::remaster
