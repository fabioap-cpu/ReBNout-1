#pragma once

#ifdef BO2_LOCAL_STAGES
#include <array>
#include <cstdint>
#include <optional>
#include <type_traits>

#include "gpu/backend_common.h"

namespace gpu {

// Per-draw inputs that survive the handoff to the Remaster worker. Only
// fixed transforms read the matrices, and only vehicle shaders use the
// four packed colours. Texture dimensions and target scale are bound later.
struct NativeUniforms {
    struct Position {
        std::array<float, 16> world, view, projection;
        Viewport viewport;
    };
    struct Vehicle {
        uint32_t tint, reflectionWeight, opacityBias, coverage;
    };

    std::optional<Position> position;
    std::optional<Vehicle> vehicle;
    std::array<float, 4> diffuse{};
    std::array<float, 4> fog{};
    uint32_t fogColour = 0;
    float depthScale = 1, offsetUnits = 0;
    float nearW = 0, farW = 0;
    uint8_t alphaReference = 0, alphaTest = 0, shadowTest = 0;
    bool specular = false, fogEnabled = false, wBuffer = false;
    bool points = false, viewportOffset = false;
};
static_assert(std::is_trivially_copyable_v<NativeUniforms>);

// viewportOffset comes from the already captured NativeVertexStage.
NativeUniforms CaptureNativeUniforms(const State& s, const DrawShaders& sh, Topology topology, bool viewportOffset);
void FillNativeUniforms(const NativeUniforms& inputs, const DrawShaders& sh, GuestExtent size,
                        const StageInfo& stages, const TextureDesc& colourMap, float targetScale, DrawConstants& c);

}  // namespace gpu
#endif
