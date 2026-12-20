#pragma once

#include <array>
#include <cstdint>

namespace gpu::remaster {

using Row = std::array<float, 4>;
using Registers = std::array<Row, 192>;

// The four components in each row are also the constant-buffer layout.
// Basis vectors convert world axes to view axes. Distances are in track units.
struct Camera {
    float halfWidth = 0.78f, halfHeight = 0.59f;
    float fogRed = 0.55f, fogGreen = 0.58f, fogBlue = 0.64f;
    Row right{1, 0, 0, 0}, up{0, 1, 0, 0}, forward{0, 0, 1, 0};
    Row eye{};
    Row screen{};
    Row viewport{0, 0, 1, 1}; // normalized origin and extent on the shared back buffer
    float depthScale = 1, depthBias = 0;
    Row sun{0.65f, 0.74f, 0.18f, 0};
    Row sunlight{1, 0.93f, 0.82f, 1};
    bool measured = false, directional = false;

    bool readWorld(const Registers& registers, const float* fog, bool gloss);
};

// The root constants for a single depth pass. Positions are in view space,
// using exactly the same deformed vertices as the colour pass.
struct LightProjection {
    Row x, y, z, projection;
};
static_assert(sizeof(LightProjection) == 16 * sizeof(float));

// Three overlapping directional cascades share the same light axes. A
// fourth layer looks up from below the road, storing the nearest point of
// the moving vehicles. Its depth measures clearance, even on a bank or jump.
struct ShadowViews {
    static constexpr unsigned size = 2048;
    static constexpr unsigned cascades = 3;
    static constexpr unsigned contact = cascades;
    static constexpr unsigned layers = cascades + 1;
    static constexpr float depthRange = 384.0f;
    static constexpr float contactRadius = 24.0f;

    Row side, vertical, depth;
    std::array<Row, cascades> cascade;
    std::array<LightProjection, layers> views;
    explicit ShadowViews(const Camera& camera);
};

} // namespace gpu::remaster
