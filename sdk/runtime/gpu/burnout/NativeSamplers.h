#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d12.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <type_traits>

#include "gpu/state.h"

namespace gpu {

// Per-draw inputs. The bound image and the user's AF setting are only
// available later, when the render thread builds its descriptor table.
struct NativeSamplers {
    struct Entry {
        float bias, minimumLod;
        std::array<uint8_t, 4> border;  // RGBA, normalized when emitting the descriptor
        uint8_t filter, anisotropy;
        uint8_t addressU : 4;
        uint8_t addressV : 4;
        uint8_t addressW : 4;
        uint8_t wrapU : 1;
        uint8_t wrapV : 1;
        uint8_t transformed : 1;
        uint8_t mipmapped : 1;
    };
    std::array<Entry, 4> stages{};
    uint8_t comparison = D3D12_COMPARISON_FUNC_ALWAYS;
    bool wraps = false;
};
static_assert(sizeof(NativeSamplers::Entry) == 16);
static_assert(std::is_trivially_copyable_v<NativeSamplers>);

namespace native_sampler_detail {

inline D3D12_TEXTURE_ADDRESS_MODE Address(uint32_t value) {
    switch (value) {
        case 2: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
        case 3: case 5: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        case 4: return D3D12_TEXTURE_ADDRESS_MODE_BORDER;
        default: return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    }
}

}  // namespace native_sampler_detail

inline NativeSamplers CaptureNativeSamplers(const State& s) {
    constexpr uint32_t wrap = 1, linear = 2, anisotropic = 3;
    NativeSamplers result;
    const auto comparison = s.rs[kRsShadowFunc];
    if (comparison >= 0x200 && comparison <= 0x207)
        result.comparison = uint8_t(comparison - 0x200 + 1);

    for (size_t i = 0; i < result.stages.size(); ++i) {
        const auto& t = s.tss[i];
        auto& e = result.stages[i];
        const auto minify = t[kTssMinFilter];
        const auto magnify = t[kTssMagFilter];
        const auto mip = t[kTssMipFilter];
        const auto fmin = minify >= linear ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
        const auto fmag = magnify >= linear ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
        const auto fmip = mip == linear ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
        e.filter = uint8_t(fmin << 4 | fmag << 2 | fmip);
        e.mipmapped = mip != 0;
        e.anisotropy = minify == anisotropic || magnify == anisotropic
                           ? uint8_t(std::clamp(t[kTssMaxAnisotropy], 1u, 16u)) : 1;

        e.addressU = uint8_t(native_sampler_detail::Address(t[kTssAddressU]));
        e.addressV = uint8_t(native_sampler_detail::Address(t[kTssAddressV]));
        e.addressW = uint8_t(native_sampler_detail::Address(t[kTssAddressW]));
        // Unknown modes also map to wrap, but only an explicit wrap request
        // participates in the unit-coordinate clamp used for HUD edges.
        e.wrapU = t[kTssAddressU] == wrap;
        e.wrapV = t[kTssAddressV] == wrap;
        result.wraps |= e.wrapU || e.wrapV;
        e.transformed = ((t[kTssTexCoordIndex] >> 16) & 7) || (t[kTssTextureTransformFlags] & 7);

        e.bias = std::clamp(std::bit_cast<float>(t[kTssMipLodBias]), D3D12_MIP_LOD_BIAS_MIN, D3D12_MIP_LOD_BIAS_MAX);
        e.minimumLod = float(t[kTssMaxMipLevel]);
        const auto argb = t[kTssBorderColor];
        e.border = {uint8_t(argb >> 16), uint8_t(argb >> 8), uint8_t(argb), uint8_t(argb >> 24)};
    }
    return result;
}

// SpriteStageZero replaces stage zero with stage three. Disabling colour
// and alpha on the remaining stages leaves their sampler state intact.
inline void RemapSpriteSamplers(NativeSamplers& samplers) {
    samplers.stages[0] = samplers.stages[3];
    samplers.wraps = false;
    for (const auto& e : samplers.stages) samplers.wraps |= e.wrapU || e.wrapV;
}

inline D3D12_SAMPLER_DESC ResolveNativeSampler(const NativeSamplers& samplers, int stage, uint32_t mipLevels,
                                               bool shadow, bool vectorArt, bool clamp, bool fixed, uint32_t aniso) {
    const auto& e = samplers.stages[size_t(stage)];
    D3D12_SAMPLER_DESC sd{};
    sd.Filter = D3D12_FILTER(e.filter);
    const bool linearMin = D3D12_DECODE_MIN_FILTER(sd.Filter) == D3D12_FILTER_TYPE_LINEAR;
    const bool linearMag = D3D12_DECODE_MAG_FILTER(sd.Filter) == D3D12_FILTER_TYPE_LINEAR;
    const bool force = aniso && linearMin && e.mipmapped && mipLevels > 1 && !shadow;
    const uint32_t samples = force ? aniso : e.anisotropy;
    if (samples > 1) {
        sd.Filter = D3D12_FILTER_ANISOTROPIC;
        sd.MaxAnisotropy = std::min(samples, 16u);
    }

    if (fixed && e.transformed) clamp = false;
    sd.AddressU = clamp && e.wrapU ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE(e.addressU);
    sd.AddressV = clamp && e.wrapV ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE(e.addressV);
    sd.AddressW = D3D12_TEXTURE_ADDRESS_MODE(e.addressW);
    sd.MipLODBias = e.bias;
    sd.MinLOD = e.minimumLod;
    sd.MaxLOD = e.mipmapped ? D3D12_FLOAT32_MAX : sd.MinLOD;
    for (size_t i = 0; i < e.border.size(); ++i) sd.BorderColor[i] = e.border[i] / 255.0f;

    if (vectorArt) {
        sd.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        sd.MipLODBias = -.42f;
        sd.MinLOD = 0;
        sd.MaxLOD = 2;
    }
    // A shadow overrides the selected filter, even for an atlas binding.
    // Reversed depth already accounts for the opposite comparison order.
    if (shadow) {
        sd.Filter = linearMin || linearMag ? D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT
                                           : D3D12_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
        sd.ComparisonFunc = D3D12_COMPARISON_FUNC(samplers.comparison);
        sd.MaxAnisotropy = 0;
    }
    return sd;
}

}  // namespace gpu
